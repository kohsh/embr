//
// Embr STM32F411 and STM32G474 twins: SPI1 (RM0383 20, RM0440 39), with its DMA
// (EmbrStm32Dma.cs) both ways at once and each byte taking its time on the wire, which
// cancelling and waiting tasks need to be tested. Renode's own SPI does neither.
//
// What the manuals forbid is logged as an error: changing BR, CPOL or CPHA while SPE is
// set, writing DR while it isn't, and losing a byte (OVR).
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
    public class EmbrStm32Spi : NullRegistrationPointPeripheralContainer<ISPIPeripheral>,
                                IDoubleWordPeripheral, IWordPeripheral, IBytePeripheral, IKnownSize
    {
        private const uint Cr1Cpha   = 1U << 0;
        private const uint Cr1Cpol   = 1U << 1;
        private const uint Cr1Mstr   = 1U << 2;
        private const uint Cr1Spe    = 1U << 6;
        private const uint Cr1CfgMask = 0x003FU; // CPHA, CPOL, MSTR, BR[2:0]

        private const uint Cr2Rxdmaen = 1U << 0;
        private const uint Cr2Txdmaen = 1U << 1;

        private const uint SrRxne = 1U << 0;
        private const uint SrTxe  = 1U << 1;
        private const uint SrOvr  = 1U << 6;
        private const uint SrBsy  = 1U << 7;

        private const ulong SliceUs = 100;

        private readonly IMachine machine;
        private readonly IEmbrStm32SpiDma dma;
        private readonly uint drAddress;
        private readonly uint txReq;
        private readonly uint rxReq;
        private readonly ulong pclkHz;
        private readonly int rxCapacity;
        private readonly Queue<byte> rxFifo = new Queue<byte>();
        private readonly LimitTimer dmaTimer;

        private uint cr1;
        private uint cr2;
        private uint crcpr = 7U;
        private bool ovr;
        private bool ovrDrRead;
        private bool dmaBusy;
        private int activeTxStream = -1;
        private int activeRxStream = -1;
        private uint modesSeenMask;
        private long totalBytes;

        public EmbrStm32Spi(
            IMachine machine,
            IEmbrStm32SpiDma dma = null,
            uint drAddress = 0x4001300C,
            uint txReq = 3,
            uint rxReq = 3,
            ulong pclkHz = 96000000,
            bool g4 = false) : base(machine)
        {
            this.machine = machine;
            this.dma = dma;
            this.drAddress = drAddress;
            this.txReq = txReq;
            this.rxReq = rxReq;
            this.pclkHz = pclkHz;
            this.rxCapacity = g4 ? 4 : 1;
            IRQ = new GPIO();
            dmaTimer = new LimitTimer(machine.ClockSource, 1000000, this, "spi-dma", SliceUs,
                Direction.Ascending, false, WorkMode.Periodic, true);
            dmaTimer.LimitReached += OnDmaTick;
            dma?.OnChange(OnDmaStateChanged);
            Reset();
        }

        public GPIO IRQ { get; }
        public long Size => 0x400;

        public uint GetModesSeenMask() => modesSeenMask;
        public long GetTotalBytes() => totalBytes;

        public override void Reset()
        {
            dmaTimer.Enabled = false;
            cr1 = 0;
            cr2 = 0;
            crcpr = 7U;
            ovr = false;
            ovrDrRead = false;
            dmaBusy = false;
            activeTxStream = -1;
            activeRxStream = -1;
            rxFifo.Clear();
            modesSeenMask = 0;
            totalBytes = 0;
            IRQ.Set(false);
        }

        public uint ReadDoubleWord(long offset)
        {
            switch (offset)
            {
                case 0x00: return cr1;
                case 0x04: return cr2;
                case 0x08:
                {
                    uint sr = SrTxe;
                    if (rxFifo.Count > 0) sr |= SrRxne;
                    if (ovr) sr |= SrOvr;
                    if (dmaBusy) sr |= SrBsy;
                    if (ovr && ovrDrRead)
                    {
                        ovr = false;
                        ovrDrRead = false;
                    }
                    return sr;
                }
                case 0x0C:
                {
                    if (ovr) ovrDrRead = true;
                    return rxFifo.Count > 0 ? rxFifo.Dequeue() : 0U;
                }
                case 0x10: return crcpr;
                default: return 0U;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            switch (offset)
            {
                case 0x00:
                {
                    if ((cr1 & Cr1Spe) != 0U && ((value ^ cr1) & Cr1CfgMask) != 0U)
                    {
                        this.Log(LogLevel.Error, "CR1 clock/mode modified while SPE=1 (RM0383 s20.3.3 / RM0440 s40.4.9)");
                    }
                    cr1 = value;
                    if ((cr1 & Cr1Spe) == 0U)
                    {
                        StopDma();
                    }
                    else
                    {
                        OnDmaStateChanged();
                    }
                    return;
                }
                case 0x04:
                    cr2 = value;
                    if ((cr2 & Cr2Txdmaen) == 0U)
                    {
                        StopDma();
                    }
                    else
                    {
                        OnDmaStateChanged();
                    }
                    return;
                case 0x0C:
                {
                    if ((cr1 & Cr1Spe) == 0U)
                    {
                        this.Log(LogLevel.Error, "Write to SPI_DR while SPE=0 ignored");
                        return;
                    }
                    var rx = TransferOne((byte)(value & 0xFFU));
                    if (rxFifo.Count >= rxCapacity)
                    {
                        ovr = true;
                        ovrDrRead = false;
                    }
                    else
                    {
                        rxFifo.Enqueue(rx);
                    }
                    return;
                }
                case 0x10:
                    crcpr = value;
                    return;
            }
        }

        public ushort ReadWord(long offset) => (ushort)ReadDoubleWord(offset);
        public void WriteWord(long offset, ushort value) => WriteDoubleWord(offset, value);
        public byte ReadByte(long offset) => (byte)ReadDoubleWord(offset);
        public void WriteByte(long offset, byte value) => WriteDoubleWord(offset, value);

        public void OnDmaStateChanged()
        {
            if (dma == null)
            {
                return;
            }
            if (dmaBusy)
            {
                // If firmware disabled TX or RX DMA stream mid-transfer (cancel), stop immediately.
                if (activeTxStream >= 0 && !dma.IsEnabled(activeTxStream))
                {
                    StopDma();
                }
                else if (activeRxStream >= 0 && !dma.IsEnabled(activeRxStream))
                {
                    StopDma();
                }
                return;
            }

            if ((cr1 & Cr1Spe) == 0U || (cr2 & Cr2Txdmaen) == 0U)
            {
                return;
            }
            if (!dma.TryGetArmedStream(drAddress, txReq, true, out var txStream))
            {
                return;
            }
            int rxStream = -1;
            if ((cr2 & Cr2Rxdmaen) != 0U)
            {
                if (!dma.TryGetArmedStream(drAddress, rxReq, false, out rxStream))
                {
                    return;
                }
            }
            activeTxStream = txStream;
            activeRxStream = rxStream;
            dmaBusy = true;

            var bytes = dma.Remaining(activeTxStream);
            var totalUs = ComputeTransferUs(bytes);
            var period = (totalUs < SliceUs) ? Math.Max(1UL, totalUs) : SliceUs;
            dmaTimer.Limit = period;
            dmaTimer.Value = 0;
            dmaTimer.Enabled = true;
        }

        private void StopDma()
        {
            dmaTimer.Enabled = false;
            dmaBusy = false;
            activeTxStream = -1;
            activeRxStream = -1;
        }

        private ulong SpiClockHz()
        {
            var br = (int)((cr1 >> 3) & 0x7U);
            return Math.Max(1UL, pclkHz / (2UL << br));
        }

        private ulong ComputeTransferUs(uint byteCount)
        {
            var clk = SpiClockHz();
            var us = ((ulong)byteCount * 8UL * 1000000UL + clk - 1UL) / clk;
            return Math.Max(1UL, us);
        }

        private byte TransferOne(byte tx)
        {
            var mode = (((cr1 & Cr1Cpol) != 0U) ? 2U : 0U) | (((cr1 & Cr1Cpha) != 0U) ? 1U : 0U);
            var bit = 1U << (int)mode;
            if ((modesSeenMask & bit) == 0U)
            {
                modesSeenMask |= bit;
                this.Log(LogLevel.Info, "spi: mode {0}", mode);
            }
            totalBytes++;
            return RegisteredPeripheral != null ? RegisteredPeripheral.Transmit(tx) : (byte)0xFF;
        }

        private void OnDmaTick()
        {
            if (!dmaBusy || dma == null || activeTxStream < 0 || !dma.IsEnabled(activeTxStream) ||
                (cr2 & Cr2Txdmaen) == 0U || (cr1 & Cr1Spe) == 0U)
            {
                StopDma();
                return;
            }

            var bytesPerSlice = (uint)Math.Max(1UL, (SpiClockHz() * dmaTimer.Limit) / (8UL * 1000000UL));
            var rem = dma.Remaining(activeTxStream);
            var n = Math.Min(rem, bytesPerSlice);

            for (uint i = 0; i < n; i++)
            {
                if (!dma.ReadTxByte(activeTxStream, out var txByte))
                {
                    break;
                }
                var rxByte = TransferOne(txByte);
                if (activeRxStream >= 0)
                {
                    dma.WriteRxByte(activeRxStream, rxByte);
                }
            }

            if (dma.Remaining(activeTxStream) == 0U)
            {
                var txDone = activeTxStream;
                var rxDone = activeRxStream;
                StopDma();
                dma.CompleteStream(txDone);
                if (rxDone >= 0)
                {
                    dma.CompleteStream(rxDone);
                }
            }
        }
    }
}
