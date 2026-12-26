//
// EmbrStm32F4I2c.cs - STM32F4 I2C controller digital twin for Renode
// (ST RM0383 §18: Inter-integrated circuit (I2C) interface).
//
// Replaces Renode's built-in STM32F1_I2C on STM32F411 because STM32F1_I2C
// rejects CR2.FREQ = 48 MHz (F1 caps at 36 MHz; F411 APB1 is 48 MHz, max 50),
// leaves CCR/TRISE/CR1.ACK unimplemented, and does not drive standard RXNE
// reads.
//
// Manual enforcement (RM0383):
//  - §18.6.2: CR2.FREQ must be 2..50 MHz (4..50 MHz in Fast mode).
//  - §18.6.8/§18.6.9: CCR and TRISE writes while CR1.PE = 1 are forbidden
//    (logged as error and ignored). CCR == 0 refuses to start a transfer.
//  - §18.6.6/§18.6.7: ADDR cleared only by reading SR1 followed by SR2.
//
using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.I2C;

namespace Antmicro.Renode.Peripherals.I2C
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class EmbrStm32F4I2c : SimpleContainer<II2CPeripheral>, IDoubleWordPeripheral, IKnownSize
    {
        private const long RegCr1 = 0x00;
        private const long RegCr2 = 0x04;
        private const long RegOar1 = 0x08;
        private const long RegOar2 = 0x0C;
        private const long RegDr = 0x10;
        private const long RegSr1 = 0x14;
        private const long RegSr2 = 0x18;
        private const long RegCcr = 0x1C;
        private const long RegTrise = 0x20;
        private const long RegFltr = 0x24;

        private const uint Cr1Pe = 1U << 0;
        private const uint Cr1Start = 1U << 8;
        private const uint Cr1Stop = 1U << 9;
        private const uint Cr1Ack = 1U << 10;
        private const uint Cr1Swrst = 1U << 15;

        private const uint Cr2Iterren = 1U << 8;
        private const uint Cr2Itevten = 1U << 9;
        private const uint Cr2Itbufen = 1U << 10;

        private const uint Sr1Sb = 1U << 0;
        private const uint Sr1Addr = 1U << 1;
        private const uint Sr1Btf = 1U << 2;
        private const uint Sr1Rxne = 1U << 6;
        private const uint Sr1Txe = 1U << 7;
        private const uint Sr1Berr = 1U << 8;
        private const uint Sr1Arlo = 1U << 9;
        private const uint Sr1Af = 1U << 10;

        private const uint Sr2Msl = 1U << 0;
        private const uint Sr2Busy = 1U << 1;
        private const uint Sr2Tra = 1U << 2;

        private readonly uint pclkHz;
        private uint cr1;
        private uint cr2;
        private uint oar1;
        private uint oar2;
        private uint sr1;
        private uint sr2;
        private uint ccr;
        private uint trise;
        private uint fltr;
        private bool sr1ReadForAddr;
        private bool loggedScl;

        private II2CPeripheral activeSlave;
        private bool inReadPhase;
        private bool stopAfterRead;
        private int rxTrailingBytes;
        private readonly List<byte> txBuf = new List<byte>();
        private byte rxLatched;

        public EmbrStm32F4I2c(IMachine machine, uint pclkHz = 48000000) : base(machine)
        {
            this.pclkHz = pclkHz;
            EventInterrupt = new GPIO();
            ErrorInterrupt = new GPIO();
            Reset();
        }

        public GPIO EventInterrupt { get; }
        public GPIO ErrorInterrupt { get; }
        public long Size => 0x400;

        public uint GetSclHz()
        {
            uint ccrVal = ccr & 0x0FFFU;
            if(ccrVal == 0U)
            {
                return 0U;
            }
            bool fast = (ccr & 0x8000U) != 0U;
            bool duty = (ccr & 0x4000U) != 0U;
            uint denom = !fast ? (2U * ccrVal) : (duty ? (25U * ccrVal) : (3U * ccrVal));
            return pclkHz / denom;
        }

        public override void Reset()
        {
            cr1 = 0;
            cr2 = 0;
            oar1 = 0;
            oar2 = 0;
            sr1 = 0;
            sr2 = 0;
            ccr = 0;
            trise = 2;
            fltr = 0;
            sr1ReadForAddr = false;
            loggedScl = false;
            activeSlave = null;
            inReadPhase = false;
            stopAfterRead = false;
            rxTrailingBytes = 0;
            txBuf.Clear();
            UpdateInterrupts();
        }

        public uint ReadDoubleWord(long offset)
        {
            switch(offset)
            {
            case RegCr1: return cr1;
            case RegCr2: return cr2;
            case RegOar1: return oar1;
            case RegOar2: return oar2;
            case RegDr: return ReadData();
            case RegSr1:
                sr1ReadForAddr = (sr1 & Sr1Addr) != 0U;
                return sr1;
            case RegSr2:
                if(sr1ReadForAddr)
                {
                    sr1ReadForAddr = false;
                    sr1 &= ~Sr1Addr;
                    if(inReadPhase && activeSlave != null)
                    {
                        var bytes = activeSlave.Read(1);
                        rxLatched = bytes.Length > 0 ? bytes[0] : (byte)0xFF;
                        // RM0383 §18.3.3: when ACK=1 at ADDR clear, the shift
                        // register receives one trailing byte after ACK is cleared.
                        rxTrailingBytes = (cr1 & Cr1Ack) != 0U ? 1 : 0;
                        sr1 |= Sr1Rxne;
                    }
                    UpdateInterrupts();
                }
                return sr2;
            case RegCcr: return ccr;
            case RegTrise: return trise;
            case RegFltr: return fltr;
            default: return 0;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            switch(offset)
            {
            case RegCr1:
                WriteCr1(value);
                break;
            case RegCr2:
                {
                    uint freq = value & 0x3FU;
                    if(freq != 0U && (freq < 2U || freq > 50U))
                    {
                        this.Log(LogLevel.Error, "RM0383 §18.6.2: invalid CR2.FREQ={0} MHz (allowed 2..50)", freq);
                    }
                    cr2 = value & 0x1FFFU;
                    UpdateInterrupts();
                }
                break;
            case RegOar1:
                oar1 = value;
                break;
            case RegOar2:
                oar2 = value;
                break;
            case RegDr:
                WriteData((byte)(value & 0xFFU));
                break;
            case RegSr1:
                // Error flags are rc_w0 (cleared by writing 0).
                sr1 &= value | ~(Sr1Berr | Sr1Arlo | Sr1Af);
                UpdateInterrupts();
                break;
            case RegCcr:
                if((cr1 & Cr1Pe) != 0U)
                {
                    this.Log(LogLevel.Error, "RM0383 §18.6.8: CCR written while PE=1; ignored");
                    return;
                }
                ccr = value & 0xCFFFU;
                loggedScl = false;
                break;
            case RegTrise:
                if((cr1 & Cr1Pe) != 0U)
                {
                    this.Log(LogLevel.Error, "RM0383 §18.6.9: TRISE written while PE=1; ignored");
                    return;
                }
                trise = value & 0x3FU;
                break;
            case RegFltr:
                fltr = value;
                break;
            }
        }

        private void WriteCr1(uint value)
        {
            if((value & Cr1Swrst) != 0U)
            {
                cr1 = Cr1Swrst;
                AbortBus();
                return;
            }
            bool wasPe = (cr1 & Cr1Pe) != 0U;
            bool nowPe = (value & Cr1Pe) != 0U;
            cr1 = value & ~(Cr1Start | Cr1Stop);

            if(wasPe && !nowPe)
            {
                AbortBus();
                return;
            }
            if(!nowPe)
            {
                return;
            }
            if((value & Cr1Stop) != 0U)
            {
                if(inReadPhase && (sr1 & Sr1Rxne) != 0U)
                {
                    // Defer STOP until buffered RX byte(s) are drained from DR.
                    stopAfterRead = true;
                }
                else
                {
                    FlushTx();
                    activeSlave?.FinishTransmission();
                    activeSlave = null;
                    inReadPhase = false;
                    stopAfterRead = false;
                    rxTrailingBytes = 0;
                    sr1 &= ~(Sr1Sb | Sr1Addr | Sr1Txe | Sr1Btf);
                    sr2 &= ~(Sr2Msl | Sr2Busy | Sr2Tra);
                    UpdateInterrupts();
                }
            }
            if((value & Cr1Start) != 0U)
            {
                if((ccr & 0x0FFFU) == 0U)
                {
                    this.Log(LogLevel.Error, "RM0383 §18.6.8: START with CCR=0 refused");
                    return;
                }
                uint freq = cr2 & 0x3FU;
                bool fast = (ccr & 0x8000U) != 0U;
                if(freq < (fast ? 4U : 2U) || freq > 50U)
                {
                    this.Log(LogLevel.Error, "RM0383 §18.6.2: START with invalid CR2.FREQ={0} refused", freq);
                    return;
                }
                if(!loggedScl)
                {
                    loggedScl = true;
                    this.Log(LogLevel.Info, "i2c: scl {0} Hz", GetSclHz());
                }
                // Repeated START flushes pending TX bytes before address phase.
                FlushTx();
                sr1 &= ~(Sr1Txe | Sr1Btf | Sr1Addr | Sr1Rxne);
                sr1 |= Sr1Sb;
                sr2 |= Sr2Msl | Sr2Busy;
                UpdateInterrupts();
            }
        }

        private void WriteData(byte data)
        {
            if((sr1 & Sr1Sb) != 0U)
            {
                sr1 &= ~Sr1Sb;
                int addr7 = data >> 1;
                inReadPhase = (data & 1) != 0;
                if(!TryGetByAddress(addr7, out activeSlave))
                {
                    activeSlave = null;
                    sr1 |= Sr1Af;
                    sr2 &= ~Sr2Tra;
                    UpdateInterrupts();
                    return;
                }
                sr1 |= Sr1Addr;
                if(!inReadPhase)
                {
                    sr2 |= Sr2Tra;
                    sr1 |= Sr1Txe;
                }
                else
                {
                    sr2 &= ~Sr2Tra;
                }
                UpdateInterrupts();
                return;
            }

            if(activeSlave != null && !inReadPhase)
            {
                txBuf.Add(data);
                sr1 |= Sr1Txe | Sr1Btf;
                UpdateInterrupts();
            }
        }

        private uint ReadData()
        {
            if((sr1 & Sr1Rxne) == 0U)
            {
                return rxLatched;
            }
            byte val = rxLatched;
            sr1 &= ~Sr1Rxne;
            if(activeSlave != null && inReadPhase)
            {
                if((cr1 & Cr1Ack) != 0U)
                {
                    var next = activeSlave.Read(1);
                    rxLatched = next.Length > 0 ? next[0] : (byte)0xFF;
                    sr1 |= Sr1Rxne;
                }
                else if(rxTrailingBytes > 0)
                {
                    rxTrailingBytes--;
                    var next = activeSlave.Read(1);
                    rxLatched = next.Length > 0 ? next[0] : (byte)0xFF;
                    sr1 |= Sr1Rxne;
                }
                else if(stopAfterRead)
                {
                    activeSlave.FinishTransmission();
                    activeSlave = null;
                    inReadPhase = false;
                    stopAfterRead = false;
                    sr2 &= ~(Sr2Msl | Sr2Busy | Sr2Tra);
                }
            }
            UpdateInterrupts();
            return val;
        }

        private void FlushTx()
        {
            if(activeSlave != null && txBuf.Count > 0)
            {
                activeSlave.Write(txBuf.ToArray());
                txBuf.Clear();
            }
        }

        private void AbortBus()
        {
            activeSlave?.FinishTransmission();
            activeSlave = null;
            inReadPhase = false;
            stopAfterRead = false;
            rxTrailingBytes = 0;
            txBuf.Clear();
            sr1 = 0;
            sr2 = 0;
            sr1ReadForAddr = false;
            UpdateInterrupts();
        }

        private void UpdateInterrupts()
        {
            bool evt = ((cr2 & Cr2Itevten) != 0U) &&
                       (((sr1 & (Sr1Sb | Sr1Addr | Sr1Btf)) != 0U) ||
                        (((cr2 & Cr2Itbufen) != 0U) && ((sr1 & (Sr1Txe | Sr1Rxne)) != 0U)));
            bool err = ((cr2 & Cr2Iterren) != 0U) && ((sr1 & (Sr1Berr | Sr1Arlo | Sr1Af)) != 0U);
            EventInterrupt.Set(evt);
            ErrorInterrupt.Set(err);
        }
    }
}
