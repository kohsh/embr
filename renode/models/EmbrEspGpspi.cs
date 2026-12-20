//
// Embr ESP32-P4 twin: GPSPI2 master (0x500D0000) feeding a Renode
// ISPIPeripheral (e.g. EmbrSt7789.cs registered `@ spi2`).
//
// CMD.UPDATE self-clears (the configuration is latched). CMD.USR runs one
// user transaction at once: the command phase (USR_COMMAND, USER2 value
// low byte first), the address phase (USR_ADDR, ADDR left-aligned, high
// byte first), dummy cycles (skipped), then MS_DLEN+1 data bits - MOSI from
// W0..W15 (W8.. with USR_MOSI_HIGHPART) or, with DMA_TX_ENA, from the AXI
// GDMA channel whose PERI_SEL is SPI2 (dmaPeripheral = 1); MISO (with
// USR_MISO, or both ways with DOUTDIN) into W0.. or the GDMA RX channel
// with DMA_RX_ENA. Bytes go MSB first (WR/RD_BIT_ORDER LSB-first modes
// reverse bits). The peripheral sees FinishTransmission at the end unless
// CS_KEEP_ACTIVE. SPI2_CS0 (signal 62) and SPI2_CK (53) are driven low/
// high on the GPIO matrix around it. Then USR clears and TRANS_DONE
// (DMA_INT_RAW bit 12) is set; DMA_INT_ST = RAW & ENA drives IRQ
// (ETS_SPI2_INTR_SOURCE); DMA_INT_SET sets bits.
//
// Monitor: `spi2 GetTransactions`, `spi2 GetBytesOut`.
//
using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.SPI;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class EmbrEspGpspi : NullRegistrationPointPeripheralContainer<ISPIPeripheral>, IDoubleWordPeripheral, IKnownSize
    {
        public EmbrEspGpspi(IMachine machine, EmbrEspGdma dma = null, EmbrEspP4Gpio gpio = null,
                            int dmaPeripheral = 1, int csSignal = 62, int clkSignal = 53) : base(machine)
        {
            this.dma = dma;
            this.gpio = gpio;
            this.dmaPeripheral = dmaPeripheral;
            this.csSignal = csSignal;
            this.clkSignal = clkSignal;
            IRQ = new GPIO();
            Reset();
        }

        public GPIO IRQ { get; }

        public long Size => 0x1000;

        public long GetTransactions() => transactions;

        public long GetBytesOut() => bytesOut;

        public override void Reset()
        {
            Array.Clear(regs, 0, regs.Length);
            regs[Clock / 4] = 0x80003043;   // SPI_CLOCK reset value
            regs[User / 4] = 0x800000C0;    // USR_COMMAND, CS_HOLD, CS_SETUP
            regs[User1 / 4] = 0xB8410007;
            regs[User2 / 4] = 0x70000000;
            regs[Date / 4] = 0x2207202;
            IRQ.Set(false);
            gpio?.SetSignalOutput(csSignal, true);
        }

        public uint ReadDoubleWord(long offset)
        {
            if(offset == DmaConf)
            {
                return regs[DmaConf / 4] | 0x1U;   // DMA_OUTFIFO_EMPTY: transfers finish at once
            }
            return offset >= 0 && offset < Size ? regs[offset / 4] : 0;
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            if(offset < 0 || offset >= Size)
            {
                return;
            }
            switch(offset)
            {
            case Cmd:
                regs[Cmd / 4] = value & ~(UpdateBit | UsrBit);
                if((value & UsrBit) != 0)
                {
                    Execute();
                }
                return;
            case IntClr:
                regs[IntRaw / 4] &= ~value;
                UpdateIrq();
                return;
            case IntSet:
                regs[IntRaw / 4] |= value;
                UpdateIrq();
                return;
            case IntEna:
                regs[IntEna / 4] = value;
                UpdateIrq();
                return;
            case IntRaw: case IntSt: case Date:
                return;
            case DmaConf:
                regs[DmaConf / 4] = value & ~(0x7U << 29);   // AFIFO resets self-clear
                return;
            }
            regs[offset / 4] = value;
        }

        private void Execute()
        {
            var user = regs[User / 4];
            var ctrl = regs[Ctrl / 4];
            var lsbFirstTx = ((ctrl >> 25) & 0x3) != 0;
            var lsbFirstRx = ((ctrl >> 23) & 0x3) != 0;
            var tx = new List<byte>();
            if((user & (1U << 31)) != 0)
            {
                var bits = (int)((regs[User2 / 4] >> 28) & 0xF) + 1;
                var v = regs[User2 / 4] & 0xFFFF;
                for(var i = 0; i < (bits + 7) / 8; i++)
                {
                    tx.Add((byte)(v >> (8 * i)));
                }
            }
            if((user & (1U << 30)) != 0)
            {
                var bits = (int)((regs[User1 / 4] >> 27) & 0x1F) + 1;
                var a = regs[Addr / 4];
                for(var i = 0; i < (bits + 7) / 8; i++)
                {
                    tx.Add((byte)(a >> (24 - 8 * i)));
                }
            }
            var headerLen = tx.Count;
            var dataBytes = (int)((regs[MsDlen / 4] & 0x3FFFF) + 1 + 7) / 8;
            var mosi = (user & (1U << 27)) != 0;
            var miso = (user & (1U << 28)) != 0;
            var fullDuplex = (user & 1U) != 0;
            var dmaConf = regs[DmaConf / 4];
            if(mosi)
            {
                var data = new byte[dataBytes];
                if((dmaConf & DmaTxEna) != 0 && dma != null)
                {
                    var got = dma.PullOut(dmaPeripheral, data, dataBytes);
                    if(got < dataBytes)
                    {
                        this.Log(LogLevel.Warning, "DMA underrun: {0} of {1} bytes", got, dataBytes);
                    }
                }
                else
                {
                    var start = (user & (1U << 25)) != 0 ? 8 : 0;
                    for(var i = 0; i < dataBytes && start * 4 + i < 64; i++)
                    {
                        data[i] = (byte)(regs[W0 / 4 + start + i / 4] >> (8 * (i % 4)));
                    }
                }
                tx.AddRange(data);
            }

            var rx = new List<byte>();
            gpio?.SetSignalOutput(csSignal, false);
            var dev = RegisteredPeripheral;
            foreach(var b in tx)
            {
                var o = lsbFirstTx ? Reverse(b) : b;
                var r = dev != null ? dev.Transmit(o) : (byte)0xFF;
                rx.Add(lsbFirstRx ? Reverse(r) : r);
            }
            if(miso && !mosi)
            {
                for(var i = 0; i < dataBytes; i++)
                {
                    var r = dev != null ? dev.Transmit(0xFF) : (byte)0xFF;
                    rx.Add(lsbFirstRx ? Reverse(r) : r);
                }
            }
            if((regs[Misc / 4] & (1U << 30)) == 0)
            {
                dev?.FinishTransmission();
                gpio?.SetSignalOutput(csSignal, true);
            }
            gpio?.SetSignalOutput(clkSignal, (regs[Misc / 4] & (1U << 29)) != 0);
            bytesOut += tx.Count;
            transactions++;

            if(miso || fullDuplex)
            {
                var inData = rx.GetRange(miso && !mosi ? headerLen : headerLen, Math.Min(dataBytes, Math.Max(0, rx.Count - headerLen))).ToArray();
                if((dmaConf & DmaRxEna) != 0 && dma != null)
                {
                    dma.PushIn(dmaPeripheral, inData, true);
                }
                else
                {
                    var start = (user & (1U << 24)) != 0 ? 8 : 0;
                    for(var i = 0; i < inData.Length && start * 4 + i < 64; i++)
                    {
                        var w = W0 / 4 + start + i / 4;
                        var sh = 8 * (i % 4);
                        regs[w] = (regs[w] & ~(0xFFU << sh)) | ((uint)inData[i] << sh);
                    }
                }
            }
            regs[IntRaw / 4] |= TransDone;
            UpdateIrq();
        }

        private static byte Reverse(byte b)
        {
            byte r = 0;
            for(var i = 0; i < 8; i++)
            {
                if((b & (1 << i)) != 0)
                {
                    r |= (byte)(0x80 >> i);
                }
            }
            return r;
        }

        private void UpdateIrq()
        {
            regs[IntSt / 4] = regs[IntRaw / 4] & regs[IntEna / 4];
            IRQ.Set(regs[IntSt / 4] != 0);
        }

        private const long Cmd = 0x0, Addr = 0x4, Ctrl = 0x8, Clock = 0xC, User = 0x10, User1 = 0x14, User2 = 0x18;
        private const long MsDlen = 0x1C, Misc = 0x20, DmaConf = 0x30;
        private const long IntEna = 0x34, IntClr = 0x38, IntRaw = 0x3C, IntSt = 0x40, IntSet = 0x44;
        private const long W0 = 0x98, Date = 0xF0;
        private const uint UpdateBit = 1U << 23, UsrBit = 1U << 24;
        private const uint DmaRxEna = 1U << 27, DmaTxEna = 1U << 28, TransDone = 1U << 12;

        private readonly uint[] regs = new uint[0x1000 / 4];
        private readonly EmbrEspGdma dma;
        private readonly EmbrEspP4Gpio gpio;
        private readonly int dmaPeripheral;
        private readonly int csSignal;
        private readonly int clkSignal;
        private long transactions;
        private long bytesOut;
    }
}
