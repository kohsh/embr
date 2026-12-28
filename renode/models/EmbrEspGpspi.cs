//
// Embr ESP32-P4 / ESP32-S3 twin: GPSPI2 master feeding a Renode ISPIPeripheral
// (e.g. EmbrSt7789.cs, EmbrSpiNor.cs, EmbrSpiEcho.cs registered `@ spi2`).
//
// CMD.UPDATE self-clears (configuration latched). CMD.USR runs one user
// transaction: command phase, address phase, dummy cycles, then MS_DLEN+1
// data bits (MOSI from W0..W15 or GDMA TX; MISO into W0..W15 or GDMA RX).
//
// Non-DMA (CPU buffer) transfers complete immediately; DMA transfers are paced
// in virtual time according to SPI_CLOCK (ESP32-P4/S3 TRM GPSPI chapter) so
// FreeRTOS tasks yield while waiting and cancellation (AFIFO reset / DMA
// disable) aborts an in-flight transfer cleanly without raising TRANS_DONE.
//
// Monitor: `spi2 GetTransactions`, `spi2 GetBytesOut`, `spi2 GetModesSeenMask`.
//
using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.SPI;
using Antmicro.Renode.Peripherals.Timers;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class EmbrEspGpspi : NullRegistrationPointPeripheralContainer<ISPIPeripheral>, IDoubleWordPeripheral, IKnownSize
    {
        public EmbrEspGpspi(IMachine machine, EmbrEspGdma dma = null, EmbrEspP4Gpio gpio = null,
                            int dmaPeripheral = 1, int csSignal = 62, int clkSignal = 53,
                            long clockControl = 0) : base(machine)
        {
            this.machine = machine;
            this.clockControl = clockControl;
            this.dma = dma;
            this.gpio = gpio;
            this.dmaPeripheral = dmaPeripheral;
            this.csSignal = csSignal;
            this.clkSignal = clkSignal;
            IRQ = new GPIO();
            dmaTimer = new LimitTimer(machine.ClockSource, 1000000, this, "gpspi-dma", SliceUs,
                Direction.Ascending, false, WorkMode.Periodic, true);
            dmaTimer.LimitReached += OnDmaTick;
            Reset();
        }

        public GPIO IRQ { get; }

        public long Size => 0x1000;

        public long GetTransactions() => transactions;

        public long GetBytesOut() => bytesOut;

        public uint GetModesSeenMask() => modesSeenMask;

        public override void Reset()
        {
            AbortDma();
            Array.Clear(regs, 0, regs.Length);
            regs[Clock / 4] = 0x80003043;   // SPI_CLOCK reset value
            regs[User / 4] = 0x800000C0;    // USR_COMMAND, CS_HOLD, CS_SETUP
            regs[User1 / 4] = 0xB8410007;
            regs[User2 / 4] = 0x70000000;
            regs[Date / 4] = 0x2207202;
            modesSeenMask = 0;
            transactions = 0;
            bytesOut = 0;
            IRQ.Set(false);
            gpio?.SetSignalOutput(csSignal, true);
        }

        public uint ReadDoubleWord(long offset)
        {
            if(offset == DmaConf)
            {
                return regs[DmaConf / 4] | (dmaInFlight ? 0U : 0x1U);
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
                    StartTransaction();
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
                if(dmaInFlight && (((value & (0x7U << 29)) != 0U) || ((value & (DmaTxEna | DmaRxEna)) == 0U)))
                {
                    // AFIFO reset or DMA disable while running cancels the transfer.
                    AbortDma();
                }
                regs[DmaConf / 4] = value & ~(0x7U << 29);   // AFIFO resets self-clear
                return;
            }
            regs[offset / 4] = value;
        }

        private void RecordMode()
        {
            var cpol = (regs[Misc / 4] & (1U << 29)) != 0U;
            // CK_OUT_EDGE together with CK_IDLE_EDGE gives the phase (TRM, "SPI clock modes").
            var outEdge = (regs[User / 4] & (1U << 9)) != 0U;
            var cpha = outEdge != cpol;
            var mode = (cpol ? 2U : 0U) | (cpha ? 1U : 0U);
            var bit = 1U << (int)mode;
            if((modesSeenMask & bit) == 0U)
            {
                modesSeenMask |= bit;
                this.Log(LogLevel.Info, "spi: mode {0}", mode);
            }
        }

        // The S3 has 80 MHz from the APB. The P4 chooses between three clocks, and divides them twice, in
        // HP_SYS_CLKRST_PERI_CLK_CTRL116.
        private ulong SourceHz()
        {
            if(clockControl == 0)
            {
                return 80000000UL;
            }
            var control = machine.SystemBus.ReadDoubleWord((ulong)clockControl);
            var source = (control & 0x7U) == 0U ? 40000000UL : (control & 0x7U) == 4U ? 480000000UL : 20000000UL;
            return source / (((control >> 4) & 0xFFU) + 1UL) / (((control >> 12) & 0xFFU) + 1UL);
        }

        private ulong SpiClockHz()
        {
            var clk = regs[Clock / 4];
            if((clk & (1U << 31)) != 0U)
            {
                return SourceHz();
            }
            var pre = ((clk >> 18) & 0xFU) + 1UL;
            var n = ((clk >> 12) & 0x3FU) + 1UL;
            return Math.Max(1000UL, SourceHz() / (pre * n));
        }

        private void StartTransaction()
        {
            RecordMode();
            var dmaConf = regs[DmaConf / 4];
            var useDma = dma != null && ((dmaConf & (DmaTxEna | DmaRxEna)) != 0U);
            if(!useDma)
            {
                ExecuteSync();
                return;
            }

            // Prepare DMA transaction and pace it across virtual time.
            var user = regs[User / 4];
            var ctrl = regs[Ctrl / 4];
            dmaLsbFirstTx = ((ctrl >> 25) & 0x3) != 0;
            dmaLsbFirstRx = ((ctrl >> 23) & 0x3) != 0;
            dmaMosi = (user & (1U << 27)) != 0;
            dmaMiso = (user & (1U << 28)) != 0;
            dmaFullDuplex = (user & 1U) != 0;
            dmaRxEnabled = (dmaConf & DmaRxEna) != 0U && (dmaMiso || dmaFullDuplex);
            dmaTxEnabled = (dmaConf & DmaTxEna) != 0U && dmaMosi;
            dmaTotalBytes = (int)((regs[MsDlen / 4] & 0x3FFFF) + 1 + 7) / 8;
            dmaDoneBytes = 0;

            gpio?.SetSignalOutput(csSignal, false);
            dmaInFlight = true;
            regs[Cmd / 4] |= UsrBit;

            var clk = SpiClockHz();
            var totalUs = ((ulong)dmaTotalBytes * 8UL * 1000000UL + clk - 1UL) / clk;
            var period = (totalUs < SliceUs) ? Math.Max(1UL, totalUs) : SliceUs;
            dmaTimer.Limit = period;
            dmaTimer.Value = 0;
            dmaTimer.Enabled = true;
        }

        private void OnDmaTick()
        {
            if(!dmaInFlight)
            {
                dmaTimer.Enabled = false;
                return;
            }

            var bytesPerSlice = (int)Math.Max(1UL, (SpiClockHz() * dmaTimer.Limit) / (8UL * 1000000UL));
            var rem = dmaTotalBytes - dmaDoneBytes;
            var n = Math.Min(rem, bytesPerSlice);
            var txChunk = new byte[n];
            if(dmaTxEnabled)
            {
                var got = dma.PullOut(dmaPeripheral, txChunk, n);
                if(got < n)
                {
                    this.Log(LogLevel.Warning, "DMA underrun: {0} of {1} bytes", got, n);
                }
            }
            else
            {
                for(var i = 0; i < n; i++) txChunk[i] = 0xFF;
            }

            var rxChunk = new byte[n];
            var dev = RegisteredPeripheral;
            for(var i = 0; i < n; i++)
            {
                var o = dmaLsbFirstTx ? Reverse(txChunk[i]) : txChunk[i];
                var r = dev != null ? dev.Transmit(o) : (byte)0xFF;
                rxChunk[i] = dmaLsbFirstRx ? Reverse(r) : r;
            }

            dmaDoneBytes += n;
            bytesOut += n;
            var isLast = dmaDoneBytes >= dmaTotalBytes;

            if(dmaRxEnabled)
            {
                dma.PushIn(dmaPeripheral, rxChunk, isLast);
            }

            if(isLast)
            {
                dmaTimer.Enabled = false;
                dmaInFlight = false;
                regs[Cmd / 4] &= ~UsrBit;
                if((regs[Misc / 4] & (1U << 30)) == 0)
                {
                    dev?.FinishTransmission();
                    gpio?.SetSignalOutput(csSignal, true);
                }
                gpio?.SetSignalOutput(clkSignal, (regs[Misc / 4] & (1U << 29)) != 0);
                transactions++;
                regs[IntRaw / 4] |= TransDone;
                UpdateIrq();
            }
        }

        private void AbortDma()
        {
            dmaTimer.Enabled = false;
            dmaInFlight = false;
            regs[Cmd / 4] &= ~UsrBit;
        }

        private void ExecuteSync()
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
            if(mosi)
            {
                var data = new byte[dataBytes];
                var start = (user & (1U << 25)) != 0 ? 8 : 0;
                for(var i = 0; i < dataBytes && start * 4 + i < 64; i++)
                {
                    data[i] = (byte)(regs[W0 / 4 + start + i / 4] >> (8 * (i % 4)));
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
                var inData = rx.GetRange(headerLen, Math.Min(dataBytes, Math.Max(0, rx.Count - headerLen))).ToArray();
                var start = (user & (1U << 24)) != 0 ? 8 : 0;
                for(var i = 0; i < inData.Length && start * 4 + i < 64; i++)
                {
                    var w = W0 / 4 + start + i / 4;
                    var sh = 8 * (i % 4);
                    regs[w] = (regs[w] & ~(0xFFU << sh)) | ((uint)inData[i] << sh);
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
        private const ulong SliceUs = 100;

        private readonly uint[] regs = new uint[0x1000 / 4];
        private readonly EmbrEspGdma dma;
        private readonly EmbrEspP4Gpio gpio;
        private readonly int dmaPeripheral;
        private readonly int csSignal;
        private readonly int clkSignal;
        private readonly IMachine machine;
        private readonly long clockControl;
        private readonly LimitTimer dmaTimer;
        private bool dmaInFlight;
        private bool dmaLsbFirstTx;
        private bool dmaLsbFirstRx;
        private bool dmaMosi;
        private bool dmaMiso;
        private bool dmaFullDuplex;
        private bool dmaRxEnabled;
        private bool dmaTxEnabled;
        private int dmaTotalBytes;
        private int dmaDoneBytes;
        private uint modesSeenMask;
        private long transactions;
        private long bytesOut;
    }
}
