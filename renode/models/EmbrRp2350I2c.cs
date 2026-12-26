//
// EmbrRp2350I2c.cs - RP2350 I2C controller (Synopsys DW_apb_i2c) digital twin
// for Renode (RP2350 Datasheet §12.2).
//
// Handles RP2350 atomic register aliases (+0x0000 RW, +0x1000 XOR, +0x2000 SET,
// +0x3000 CLR) that Pico SDK `hardware_i2c` uses, plus master TX/RX FIFOs,
// RESTART, STOP, TX_ABRT (7-bit address NACK), ABORT, and SCL frequency
// calculation from IC_FS_SCL_HCNT/LCNT + IC_FS_SPKLEN (§12.2.4.1).
//
// Manual enforcement (RP2350 Datasheet §12.2.17):
//  - Writes to IC_CON, IC_TAR, IC_*_SCL_*CNT, IC_FS_SPKLEN while IC_ENABLE[0]=1
//    are forbidden (logged as error and ignored).
//
using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.I2C;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class EmbrRp2350I2c : SimpleContainer<II2CPeripheral>, IDoubleWordPeripheral, IKnownSize
    {
        private const long RegCon = 0x00;
        private const long RegTar = 0x04;
        private const long RegDataCmd = 0x10;
        private const long RegSsSclHcnt = 0x14;
        private const long RegSsSclLcnt = 0x18;
        private const long RegFsSclHcnt = 0x1C;
        private const long RegFsSclLcnt = 0x20;
        private const long RegIntrStat = 0x2C;
        private const long RegIntrMask = 0x30;
        private const long RegRawIntrStat = 0x34;
        private const long RegRxTl = 0x38;
        private const long RegTxTl = 0x3C;
        private const long RegClrIntr = 0x40;
        private const long RegClrTxAbrt = 0x54;
        private const long RegClrStopDet = 0x60;
        private const long RegEnable = 0x6C;
        private const long RegStatus = 0x70;
        private const long RegTxflr = 0x74;
        private const long RegRxflr = 0x78;
        private const long RegSdaHold = 0x7C;
        private const long RegTxAbrtSource = 0x80;
        private const long RegEnableStatus = 0x9C;
        private const long RegFsSpklen = 0xA0;
        private const long RegCompParam1 = 0xF4;
        private const long RegCompVersion = 0xF8;
        private const long RegCompType = 0xFC;

        private const uint IntrRxFull = 1U << 2;
        private const uint IntrTxEmpty = 1U << 4;
        private const uint IntrTxAbrt = 1U << 6;
        private const uint IntrStopDet = 1U << 9;

        private const uint StatusTfnf = 1U << 1;
        private const uint StatusTfe = 1U << 2;
        private const uint StatusRfne = 1U << 3;

        private const uint Abrt7bAddrNoack = 1U << 0;

        private readonly uint clkSysHz;
        private uint icCon;
        private uint icTar;
        private uint ssHcnt;
        private uint ssLcnt;
        private uint fsHcnt;
        private uint fsLcnt;
        private uint fsSpklen;
        private uint sdaHold;
        private uint intrMask;
        private uint rawIntrLatched;
        private uint rxTl;
        private uint txTl;
        private uint icEnable;
        private uint txAbrtSource;
        private bool loggedScl;

        private readonly List<byte> txBuf = new List<byte>();
        private readonly Queue<byte> rxFifo = new Queue<byte>();

        public EmbrRp2350I2c(IMachine machine, uint clkSysHz = 150000000) : base(machine)
        {
            this.clkSysHz = clkSysHz;
            IRQ = new GPIO();
            Reset();
        }

        public GPIO IRQ { get; }
        public long Size => 0x4000;

        public uint GetSclHz()
        {
            // RP2350 Datasheet §12.2.4.1 & Pico SDK i2c_set_baudrate():
            // Period = (HCNT + SPKLEN + 7) + (LCNT + 1) = HCNT + LCNT + SPKLEN + 8.
            uint speed = (icCon >> 1) & 0x3U;
            uint hcnt = (speed == 1U) ? ssHcnt : fsHcnt;
            uint lcnt = (speed == 1U) ? ssLcnt : fsLcnt;
            uint period = hcnt + lcnt + fsSpklen + 8U;
            return period > 0U ? (clkSysHz / period) : 0U;
        }

        public override void Reset()
        {
            icCon = 0x65U;
            icTar = 0x55U;
            ssHcnt = 0x28U;
            ssLcnt = 0x2FU;
            fsHcnt = 0x06U;
            fsLcnt = 0x0DU;
            fsSpklen = 0x07U;
            sdaHold = 0x01U;
            intrMask = 0x08FFU;
            rawIntrLatched = 0;
            rxTl = 0;
            txTl = 0;
            icEnable = 0;
            txAbrtSource = 0;
            loggedScl = false;
            txBuf.Clear();
            rxFifo.Clear();
            UpdateIrq();
        }

        public uint ReadDoubleWord(long offset)
        {
            long reg = offset & 0xFFF;
            switch(reg)
            {
            case RegCon: return icCon;
            case RegTar: return icTar;
            case RegDataCmd:
                {
                    byte b = rxFifo.Count > 0 ? rxFifo.Dequeue() : (byte)0;
                    UpdateIrq();
                    return b;
                }
            case RegSsSclHcnt: return ssHcnt;
            case RegSsSclLcnt: return ssLcnt;
            case RegFsSclHcnt: return fsHcnt;
            case RegFsSclLcnt: return fsLcnt;
            case RegIntrStat: return ComputeRawIntr() & intrMask;
            case RegIntrMask: return intrMask;
            case RegRawIntrStat: return ComputeRawIntr();
            case RegRxTl: return rxTl;
            case RegTxTl: return txTl;
            case RegClrIntr:
                rawIntrLatched = 0;
                txAbrtSource = 0;
                UpdateIrq();
                return 0;
            case RegClrTxAbrt:
                rawIntrLatched &= ~IntrTxAbrt;
                txAbrtSource = 0;
                UpdateIrq();
                return 0;
            case RegClrStopDet:
                rawIntrLatched &= ~IntrStopDet;
                UpdateIrq();
                return 0;
            case RegEnable: return icEnable;
            case RegStatus:
                return StatusTfnf | StatusTfe | (rxFifo.Count > 0 ? StatusRfne : 0U);
            case RegTxflr: return 0;
            case RegRxflr: return (uint)rxFifo.Count;
            case RegSdaHold: return sdaHold;
            case RegTxAbrtSource: return txAbrtSource;
            case RegEnableStatus: return icEnable & 1U;
            case RegFsSpklen: return fsSpklen;
            case RegCompParam1: return 0x000F0F6EU;
            case RegCompVersion: return 0x3230312AU;
            case RegCompType: return 0x44570140U;
            default: return 0;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            long reg = offset & 0xFFF;
            uint alias = (uint)((offset >> 12) & 0x3);
            uint cur = PeekRegister(reg);
            uint next = ApplyAlias(cur, value, alias);

            switch(reg)
            {
            case RegCon:
                if((icEnable & 1U) != 0U)
                {
                    this.Log(LogLevel.Error, "RP2350 §12.2.17: IC_CON written while IC_ENABLE=1; ignored");
                    return;
                }
                icCon = next;
                loggedScl = false;
                break;
            case RegTar:
                if((icEnable & 1U) != 0U)
                {
                    this.Log(LogLevel.Error, "RP2350 §12.2.17: IC_TAR written while IC_ENABLE=1; ignored");
                    return;
                }
                icTar = next & 0x3FFU;
                break;
            case RegSsSclHcnt:
                if((icEnable & 1U) != 0U)
                {
                    this.Log(LogLevel.Error, "RP2350 §12.2.17: IC_SS_SCL_HCNT written while IC_ENABLE=1; ignored");
                    return;
                }
                ssHcnt = next & 0xFFFFU;
                loggedScl = false;
                break;
            case RegSsSclLcnt:
                if((icEnable & 1U) != 0U)
                {
                    this.Log(LogLevel.Error, "RP2350 §12.2.17: IC_SS_SCL_LCNT written while IC_ENABLE=1; ignored");
                    return;
                }
                ssLcnt = next & 0xFFFFU;
                loggedScl = false;
                break;
            case RegFsSclHcnt:
                if((icEnable & 1U) != 0U)
                {
                    this.Log(LogLevel.Error, "RP2350 §12.2.17: IC_FS_SCL_HCNT written while IC_ENABLE=1; ignored");
                    return;
                }
                fsHcnt = next & 0xFFFFU;
                loggedScl = false;
                break;
            case RegFsSclLcnt:
                if((icEnable & 1U) != 0U)
                {
                    this.Log(LogLevel.Error, "RP2350 §12.2.17: IC_FS_SCL_LCNT written while IC_ENABLE=1; ignored");
                    return;
                }
                fsLcnt = next & 0xFFFFU;
                loggedScl = false;
                break;
            case RegFsSpklen:
                if((icEnable & 1U) != 0U)
                {
                    this.Log(LogLevel.Error, "RP2350 §12.2.17: IC_FS_SPKLEN written while IC_ENABLE=1; ignored");
                    return;
                }
                fsSpklen = next & 0xFFU;
                loggedScl = false;
                break;
            case RegSdaHold:
                sdaHold = next & 0xFFFFFFU;
                break;
            case RegIntrMask:
                intrMask = next & 0x3FFFU;
                UpdateIrq();
                break;
            case RegRxTl:
                rxTl = next & 0xFFU;
                UpdateIrq();
                break;
            case RegTxTl:
                txTl = next & 0xFFU;
                UpdateIrq();
                break;
            case RegEnable:
                if((next & 2U) != 0U)
                {
                    // ABORT self-clears and drops pending TX/RX state.
                    txBuf.Clear();
                    rxFifo.Clear();
                    next &= ~2U;
                }
                icEnable = next & 1U;
                if(icEnable == 0U)
                {
                    txBuf.Clear();
                    rxFifo.Clear();
                }
                UpdateIrq();
                break;
            case RegDataCmd:
                HandleDataCmd(next);
                break;
            }
        }

        private void HandleDataCmd(uint cmd)
        {
            if((icEnable & 1U) == 0U)
            {
                this.Log(LogLevel.Error, "RP2350 §12.2: IC_DATA_CMD written while IC_ENABLE=0; ignored");
                return;
            }
            if(!loggedScl)
            {
                loggedScl = true;
                this.Log(LogLevel.Info, "i2c: scl {0} Hz", GetSclHz());
            }

            int addr7 = (int)(icTar & 0x7FU);
            bool isRead = (cmd & (1U << 8)) != 0U;
            bool isStop = (cmd & (1U << 9)) != 0U;
            bool isRestart = (cmd & (1U << 10)) != 0U;

            if(!TryGetByAddress(addr7, out var slave))
            {
                txBuf.Clear();
                txAbrtSource |= Abrt7bAddrNoack;
                rawIntrLatched |= IntrTxAbrt | IntrStopDet;
                UpdateIrq();
                return;
            }

            if(isRestart && txBuf.Count > 0)
            {
                slave.Write(txBuf.ToArray());
                txBuf.Clear();
            }

            if(!isRead)
            {
                txBuf.Add((byte)(cmd & 0xFFU));
                if(isStop)
                {
                    slave.Write(txBuf.ToArray());
                    txBuf.Clear();
                    slave.FinishTransmission();
                    rawIntrLatched |= IntrStopDet;
                }
            }
            else
            {
                if(txBuf.Count > 0)
                {
                    slave.Write(txBuf.ToArray());
                    txBuf.Clear();
                }
                var got = slave.Read(1);
                rxFifo.Enqueue(got.Length > 0 ? got[0] : (byte)0xFF);
                if(isStop)
                {
                    slave.FinishTransmission();
                    rawIntrLatched |= IntrStopDet;
                }
            }
            UpdateIrq();
        }

        private uint ComputeRawIntr()
        {
            uint raw = rawIntrLatched;
            if((icEnable & 1U) != 0U)
            {
                raw |= IntrTxEmpty;
                if(rxFifo.Count > (int)rxTl)
                {
                    raw |= IntrRxFull;
                }
            }
            return raw;
        }

        private void UpdateIrq()
        {
            IRQ.Set((ComputeRawIntr() & intrMask) != 0U);
        }

        private uint PeekRegister(long reg)
        {
            switch(reg)
            {
            case RegCon: return icCon;
            case RegTar: return icTar;
            case RegSsSclHcnt: return ssHcnt;
            case RegSsSclLcnt: return ssLcnt;
            case RegFsSclHcnt: return fsHcnt;
            case RegFsSclLcnt: return fsLcnt;
            case RegFsSpklen: return fsSpklen;
            case RegSdaHold: return sdaHold;
            case RegIntrMask: return intrMask;
            case RegRxTl: return rxTl;
            case RegTxTl: return txTl;
            case RegEnable: return icEnable;
            default: return 0;
            }
        }

        private static uint ApplyAlias(uint cur, uint value, uint alias)
        {
            switch(alias)
            {
            case 1: return cur ^ value;
            case 2: return cur | value;
            case 3: return cur & ~value;
            default: return value;
            }
        }
    }
}
