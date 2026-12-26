//
// EmbrStm32Spi.cs - Reference-manual-based STM32 SPI1 + DMA twin for Renode,
// covering both STM32F411 (RM0383 s9 DMA, s20 SPI) and STM32G474 (RM0440 s11
// DMA, s12 DMAMUX, s40 SPI).
//
// Why not Renode's built-in STM32SPI + STM32DMA/STM32LDMA:
//   - Built-in STM32DMA completes M2P in 0 us synchronously, ignores CHSEL,
//     and does not run full-duplex SPI RX DMA concurrently with TX DMA.
//   - Built-in STM32LDMA + STM32SPI does not trigger TX DMA via DMAMUX at all.
//   - Neither paces transfers in virtual time, which is needed for cancel and
//     FreeRTOS os_wait tests.
//
// Enforces manual constraints and logs errors on violations:
//   - RM0383 s20.3.3 / RM0440 s40.4.9: modifying CR1 BR/CPOL/CPHA while SPE=1,
//     writing DR while SPE=0, RX overrun (OVR).
//   - RM0383 s9.3.17 (F4 DMA): enabling EN=1 before clearing pending stream
//     flags (TCIF/HTIF/TEIF), modifying stream config while EN=1, wrong CHSEL.
//   - RM0440 s11.4.4 / s12.3 (G4 DMA+DMAMUX): modifying channel config while
//     EN=1, wrong DMAREQ_ID.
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
    public interface IEmbrStm32DmaBackend
    {
        void RegisterSpi(EmbrStm32Spi spi, uint drAddr, uint txReq, uint rxReq);
        bool TryGetArmedStream(uint periphAddr, uint expectedReq, bool isTx, out int streamIdx);
        bool ReadTxByte(int streamIdx, out byte value);
        bool WriteRxByte(int streamIdx, byte value);
        uint Remaining(int streamIdx);
        bool IsEnabled(int streamIdx);
        void CompleteStream(int streamIdx);
    }

    public class EmbrStm32Dmamux : IDoubleWordPeripheral, IKnownSize
    {
        private readonly uint[] ccr = new uint[16];

        public long Size => 0x400;

        public void Reset()
        {
            Array.Clear(ccr, 0, ccr.Length);
        }

        public uint GetRequest(int muxChannel)
        {
            return (muxChannel >= 0 && muxChannel < ccr.Length) ? (ccr[muxChannel] & 0x7FU) : 0U;
        }

        public uint ReadDoubleWord(long offset)
        {
            var idx = (int)(offset / 4);
            return (idx >= 0 && idx < ccr.Length) ? ccr[idx] : 0U;
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            var idx = (int)(offset / 4);
            if (idx >= 0 && idx < ccr.Length)
            {
                ccr[idx] = value;
            }
        }
    }

    public class EmbrStm32F4Dma : IDoubleWordPeripheral, IKnownSize, INumberedGPIOOutput, IEmbrStm32DmaBackend
    {
        private const int Streams = 8;
        private readonly IMachine machine;
        private readonly Dictionary<int, IGPIO> connections = new Dictionary<int, IGPIO>();
        private readonly uint[] cr = new uint[Streams];
        private readonly uint[] ndtr = new uint[Streams];
        private readonly uint[] par = new uint[Streams];
        private readonly uint[] m0ar = new uint[Streams];
        private readonly uint[] m1ar = new uint[Streams];
        private readonly uint[] fcr = new uint[Streams];
        private readonly uint[] curMem = new uint[Streams];
        private readonly byte[] flags = new byte[Streams]; // bit5=TCIF, bit4=HTIF, bit3=TEIF, bit2=DMEIF, bit0=FEIF
        private readonly List<(EmbrStm32Spi spi, uint drAddr, uint txReq, uint rxReq)> spis =
            new List<(EmbrStm32Spi, uint, uint, uint)>();

        public EmbrStm32F4Dma(IMachine machine)
        {
            this.machine = machine;
            for (var i = 0; i < Streams; i++)
            {
                connections[i] = new GPIO();
            }
            Reset();
        }

        public IReadOnlyDictionary<int, IGPIO> Connections => connections;
        public long Size => 0x400;

        public void RegisterSpi(EmbrStm32Spi spi, uint drAddr, uint txReq, uint rxReq)
        {
            spis.Add((spi, drAddr, txReq, rxReq));
        }

        public void Reset()
        {
            Array.Clear(cr, 0, Streams);
            Array.Clear(ndtr, 0, Streams);
            Array.Clear(par, 0, Streams);
            Array.Clear(m0ar, 0, Streams);
            Array.Clear(m1ar, 0, Streams);
            Array.Clear(fcr, 0, Streams);
            Array.Clear(curMem, 0, Streams);
            Array.Clear(flags, 0, Streams);
            for (var i = 0; i < Streams; i++)
            {
                fcr[i] = 0x21U;
                connections[i].Set(false);
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            if (offset == 0x00) return PackIsr(0);
            if (offset == 0x04) return PackIsr(4);
            if (offset >= 0x10 && offset < 0x10 + Streams * 0x18)
            {
                var s = (int)((offset - 0x10) / 0x18);
                var r = (offset - 0x10) % 0x18;
                switch (r)
                {
                    case 0x00: return cr[s];
                    case 0x04: return ndtr[s];
                    case 0x08: return par[s];
                    case 0x0C: return m0ar[s];
                    case 0x10: return m1ar[s];
                    case 0x14: return fcr[s];
                }
            }
            return 0U;
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            if (offset == 0x08)
            {
                ClearIsr(0, value);
                return;
            }
            if (offset == 0x0C)
            {
                ClearIsr(4, value);
                return;
            }
            if (offset < 0x10 || offset >= 0x10 + Streams * 0x18)
            {
                return;
            }
            var s = (int)((offset - 0x10) / 0x18);
            var r = (offset - 0x10) % 0x18;
            var enabled = (cr[s] & 1U) != 0U;
            switch (r)
            {
                case 0x00:
                {
                    var wantEnable = (value & 1U) != 0U;
                    if (!enabled && wantEnable)
                    {
                        // RM0383 s9.3.17: event flags must be cleared before EN=1.
                        if ((flags[s] & 0x3DU) != 0U)
                        {
                            this.Log(LogLevel.Error, "DMA stream {0}: EN set with uncleared flags 0x{1:X2} (RM0383 s9.3.17); transfer refused", s, flags[s]);
                            cr[s] = value & ~1U;
                            return;
                        }
                        if (ndtr[s] == 0U)
                        {
                            cr[s] = value & ~1U;
                            return;
                        }
                        cr[s] = value;
                        curMem[s] = m0ar[s];
                        NotifySpis();
                    }
                    else if (enabled && !wantEnable)
                    {
                        // RM0383 s9.3.17: clearing EN aborts stream and sets TCIF.
                        cr[s] = value & ~1U;
                        flags[s] |= 0x20; // TCIF
                        UpdateIrq(s);
                        NotifySpis();
                    }
                    else
                    {
                        cr[s] = value;
                        UpdateIrq(s);
                    }
                    return;
                }
                case 0x04:
                    if (enabled)
                    {
                        this.Log(LogLevel.Error, "DMA stream {0}: write to NDTR while EN=1 ignored (RM0383 s9.5.6)", s);
                        return;
                    }
                    ndtr[s] = value & 0xFFFFU;
                    return;
                case 0x08:
                    if (enabled)
                    {
                        this.Log(LogLevel.Error, "DMA stream {0}: write to PAR while EN=1 ignored (RM0383 s9.5.7)", s);
                        return;
                    }
                    par[s] = value;
                    return;
                case 0x0C:
                    if (enabled)
                    {
                        this.Log(LogLevel.Error, "DMA stream {0}: write to M0AR while EN=1 ignored (RM0383 s9.5.8)", s);
                        return;
                    }
                    m0ar[s] = value;
                    return;
                case 0x10:
                    if (!enabled) m1ar[s] = value;
                    return;
                case 0x14:
                    fcr[s] = (fcr[s] & ~0x87U) | (value & 0x87U);
                    return;
            }
        }

        public bool TryGetArmedStream(uint periphAddr, uint expectedReq, bool isTx, out int streamIdx)
        {
            uint expectedDir = isTx ? 1U : 0U;
            for (var s = 0; s < Streams; s++)
            {
                if ((cr[s] & 1U) == 0U || ndtr[s] == 0U) continue;
                if (par[s] != periphAddr) continue;
                var dir = (cr[s] >> 6) & 0x3U;
                if (dir != expectedDir) continue;
                var ch = (cr[s] >> 25) & 0x7U;
                if (ch != expectedReq)
                {
                    this.Log(LogLevel.Error, "DMA stream {0}: CHSEL={1} does not match expected channel {2} for 0x{3:X8} (RM0383 Table 29)",
                        s, ch, expectedReq, periphAddr);
                    continue;
                }
                streamIdx = s;
                return true;
            }
            streamIdx = -1;
            return false;
        }

        public bool ReadTxByte(int s, out byte value)
        {
            if (s < 0 || (cr[s] & 1U) == 0U || ndtr[s] == 0U)
            {
                value = 0xFF;
                return false;
            }
            value = machine.SystemBus.ReadByte(curMem[s]);
            if ((cr[s] & (1U << 10)) != 0U) // MINC
            {
                curMem[s]++;
            }
            ndtr[s]--;
            return true;
        }

        public bool WriteRxByte(int s, byte value)
        {
            if (s < 0 || (cr[s] & 1U) == 0U || ndtr[s] == 0U)
            {
                return false;
            }
            machine.SystemBus.WriteByte(curMem[s], value);
            if ((cr[s] & (1U << 10)) != 0U) // MINC
            {
                curMem[s]++;
            }
            ndtr[s]--;
            return true;
        }

        public uint Remaining(int s) => (s >= 0 && s < Streams) ? ndtr[s] : 0U;
        public bool IsEnabled(int s) => (s >= 0 && s < Streams) && (cr[s] & 1U) != 0U;

        public void CompleteStream(int s)
        {
            if (s < 0 || s >= Streams) return;
            cr[s] &= ~1U;
            flags[s] |= 0x20; // TCIF
            UpdateIrq(s);
        }

        private void NotifySpis()
        {
            foreach (var entry in spis)
            {
                entry.spi.OnDmaStateChanged();
            }
        }

        private static readonly int[] StreamFlagShifts = { 0, 6, 16, 22 };

        private uint PackIsr(int baseStream)
        {
            uint v = 0;
            for (var i = 0; i < 4; i++)
            {
                v |= (uint)flags[baseStream + i] << StreamFlagShifts[i];
            }
            return v;
        }

        private void ClearIsr(int baseStream, uint mask)
        {
            for (var i = 0; i < 4; i++)
            {
                var clr = (byte)((mask >> StreamFlagShifts[i]) & 0x3DU);
                if (clr != 0)
                {
                    flags[baseStream + i] &= (byte)~clr;
                    UpdateIrq(baseStream + i);
                }
            }
        }

        private void UpdateIrq(int s)
        {
            bool active =
                (((flags[s] & 0x20) != 0) && ((cr[s] & (1U << 4)) != 0U)) || // TCIE
                (((flags[s] & 0x10) != 0) && ((cr[s] & (1U << 3)) != 0U)) || // HTIE
                (((flags[s] & 0x08) != 0) && ((cr[s] & (1U << 2)) != 0U));   // TEIE
            connections[s].Set(active);
        }
    }

    public class EmbrStm32G4Dma : IDoubleWordPeripheral, IKnownSize, INumberedGPIOOutput, IEmbrStm32DmaBackend
    {
        private const int Channels = 8;
        private readonly IMachine machine;
        private readonly EmbrStm32Dmamux dmamux;
        private readonly int muxBase;
        private readonly Dictionary<int, IGPIO> connections = new Dictionary<int, IGPIO>();
        private readonly uint[] ccr = new uint[Channels];
        private readonly uint[] cndtr = new uint[Channels];
        private readonly uint[] cpar = new uint[Channels];
        private readonly uint[] cmar = new uint[Channels];
        private readonly uint[] curMem = new uint[Channels];
        private readonly byte[] flags = new byte[Channels]; // bit0=GIF, bit1=TCIF, bit2=HTIF, bit3=TEIF
        private readonly List<(EmbrStm32Spi spi, uint drAddr, uint txReq, uint rxReq)> spis =
            new List<(EmbrStm32Spi, uint, uint, uint)>();

        public EmbrStm32G4Dma(IMachine machine, EmbrStm32Dmamux dmamux, int muxBase = 0)
        {
            this.machine = machine;
            this.dmamux = dmamux;
            this.muxBase = muxBase;
            for (var i = 0; i < Channels; i++)
            {
                connections[i] = new GPIO();
            }
            Reset();
        }

        public IReadOnlyDictionary<int, IGPIO> Connections => connections;
        public long Size => 0x400;

        public void RegisterSpi(EmbrStm32Spi spi, uint drAddr, uint txReq, uint rxReq)
        {
            spis.Add((spi, drAddr, txReq, rxReq));
        }

        public void Reset()
        {
            Array.Clear(ccr, 0, Channels);
            Array.Clear(cndtr, 0, Channels);
            Array.Clear(cpar, 0, Channels);
            Array.Clear(cmar, 0, Channels);
            Array.Clear(curMem, 0, Channels);
            Array.Clear(flags, 0, Channels);
            for (var i = 0; i < Channels; i++)
            {
                connections[i].Set(false);
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            if (offset == 0x00)
            {
                uint isr = 0;
                for (var c = 0; c < Channels; c++)
                {
                    uint f = flags[c];
                    if ((f & 0x0EU) != 0U) f |= 1U; // GIF
                    isr |= f << (c * 4);
                }
                return isr;
            }
            if (offset >= 0x08 && offset < 0x08 + Channels * 0x14)
            {
                var c = (int)((offset - 0x08) / 0x14);
                var r = (offset - 0x08) % 0x14;
                switch (r)
                {
                    case 0x00: return ccr[c];
                    case 0x04: return cndtr[c];
                    case 0x08: return cpar[c];
                    case 0x0C: return cmar[c];
                }
            }
            return 0U;
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            if (offset == 0x04)
            {
                for (var c = 0; c < Channels; c++)
                {
                    var clr = (byte)((value >> (c * 4)) & 0x0FU);
                    if ((clr & 1) != 0)
                    {
                        flags[c] = 0;
                    }
                    else
                    {
                        flags[c] &= (byte)~clr;
                    }
                    UpdateIrq(c);
                }
                return;
            }
            if (offset < 0x08 || offset >= 0x08 + Channels * 0x14)
            {
                return;
            }
            var ch = (int)((offset - 0x08) / 0x14);
            var reg = (offset - 0x08) % 0x14;
            var enabled = (ccr[ch] & 1U) != 0U;
            switch (reg)
            {
                case 0x00:
                {
                    var wantEnable = (value & 1U) != 0U;
                    if (!enabled && wantEnable)
                    {
                        if (cndtr[ch] == 0U)
                        {
                            ccr[ch] = value & ~1U;
                            return;
                        }
                        ccr[ch] = value;
                        curMem[ch] = cmar[ch];
                        NotifySpis();
                    }
                    else if (enabled && !wantEnable)
                    {
                        // RM0440 s11.4.4: clearing EN stops channel without setting TCIF.
                        ccr[ch] = value & ~1U;
                        UpdateIrq(ch);
                        NotifySpis();
                    }
                    else
                    {
                        ccr[ch] = value;
                        UpdateIrq(ch);
                    }
                    return;
                }
                case 0x04:
                    if (enabled)
                    {
                        this.Log(LogLevel.Error, "DMA channel {0}: write to CNDTR while EN=1 ignored (RM0440 s11.6.4)", ch);
                        return;
                    }
                    cndtr[ch] = value & 0xFFFFU;
                    return;
                case 0x08:
                    if (enabled)
                    {
                        this.Log(LogLevel.Error, "DMA channel {0}: write to CPAR while EN=1 ignored (RM0440 s11.6.5)", ch);
                        return;
                    }
                    cpar[ch] = value;
                    return;
                case 0x0C:
                    if (enabled)
                    {
                        this.Log(LogLevel.Error, "DMA channel {0}: write to CMAR while EN=1 ignored (RM0440 s11.6.6)", ch);
                        return;
                    }
                    cmar[ch] = value;
                    return;
            }
        }

        public bool TryGetArmedStream(uint periphAddr, uint expectedReq, bool isTx, out int streamIdx)
        {
            uint expectedDir = isTx ? 1U : 0U;
            for (var c = 0; c < Channels; c++)
            {
                if ((ccr[c] & 1U) == 0U || cndtr[c] == 0U) continue;
                if (cpar[c] != periphAddr) continue;
                var dir = (ccr[c] >> 4) & 1U;
                if (dir != expectedDir) continue;
                var req = dmamux != null ? dmamux.GetRequest(muxBase + c) : expectedReq;
                if (req != expectedReq)
                {
                    this.Log(LogLevel.Error, "DMA channel {0}: DMAMUX req={1} does not match expected {2} for 0x{3:X8} (RM0440 Table 91)",
                        c, req, expectedReq, periphAddr);
                    continue;
                }
                streamIdx = c;
                return true;
            }
            streamIdx = -1;
            return false;
        }

        public bool ReadTxByte(int c, out byte value)
        {
            if (c < 0 || (ccr[c] & 1U) == 0U || cndtr[c] == 0U)
            {
                value = 0xFF;
                return false;
            }
            value = machine.SystemBus.ReadByte(curMem[c]);
            if ((ccr[c] & (1U << 7)) != 0U) // MINC
            {
                curMem[c]++;
            }
            cndtr[c]--;
            return true;
        }

        public bool WriteRxByte(int c, byte value)
        {
            if (c < 0 || (ccr[c] & 1U) == 0U || cndtr[c] == 0U)
            {
                return false;
            }
            machine.SystemBus.WriteByte(curMem[c], value);
            if ((ccr[c] & (1U << 7)) != 0U) // MINC
            {
                curMem[c]++;
            }
            cndtr[c]--;
            return true;
        }

        public uint Remaining(int c) => (c >= 0 && c < Channels) ? cndtr[c] : 0U;
        public bool IsEnabled(int c) => (c >= 0 && c < Channels) && (ccr[c] & 1U) != 0U;

        public void CompleteStream(int c)
        {
            if (c < 0 || c >= Channels) return;
            flags[c] |= 0x02; // TCIF
            UpdateIrq(c);
        }

        private void NotifySpis()
        {
            foreach (var entry in spis)
            {
                entry.spi.OnDmaStateChanged();
            }
        }

        private void UpdateIrq(int c)
        {
            bool active =
                (((flags[c] & 0x02) != 0) && ((ccr[c] & (1U << 1)) != 0U)) || // TCIE
                (((flags[c] & 0x04) != 0) && ((ccr[c] & (1U << 2)) != 0U)) || // HTIE
                (((flags[c] & 0x08) != 0) && ((ccr[c] & (1U << 3)) != 0U));   // TEIE
            connections[c].Set(active);
        }
    }

    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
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
        private readonly IEmbrStm32DmaBackend dma;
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
            IEmbrStm32DmaBackend dma = null,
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
            dma?.RegisterSpi(this, drAddress, txReq, rxReq);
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
