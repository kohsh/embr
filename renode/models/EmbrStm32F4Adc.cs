//
// Embr STM32F411 ADC1 twin (RM0383 §11): single, scan, continuous, DMA and
// EOC-interrupt conversions with millivolt and virtual-time ramp inputs.
//
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class EmbrStm32F4Adc : IDoubleWordPeripheral, IKnownSize
    {
        private const int MaxChannels = 19;
        private const double VrefMv = 3300.0;
        // RM0383 §11.12.4-5 sample cycles.
        private static readonly int[] SampleCycles = { 3, 15, 28, 56, 84, 112, 144, 480 };

        private readonly IMachine machine;
        private readonly EmbrStm32F4Dma dma;
        private readonly uint pclk2Hz;
        private readonly object sync = new object();
        private readonly double[] channelMv = new double[MaxChannels];
        private readonly bool[] rampActive = new bool[MaxChannels];
        private readonly double[] rampStartMv = new double[MaxChannels];
        private readonly double[] rampEndMv = new double[MaxChannels];
        private readonly double[] rampStartUs = new double[MaxChannels];
        private readonly double[] rampDurationUs = new double[MaxChannels];

        private uint sr;
        private uint cr1;
        private uint cr2;
        private uint smpr1;
        private uint smpr2;
        private uint sqr1;
        private uint sqr2;
        private uint sqr3;
        private uint dr;
        private uint ccr;

        private bool converting;
        private int seqIndex;
        private ulong convGen;

        public EmbrStm32F4Adc(IMachine machine, EmbrStm32F4Dma dma = null, uint pclk2Hz = 96000000U)
        {
            this.machine = machine ?? throw new ArgumentNullException(nameof(machine));
            this.dma = dma;
            this.pclk2Hz = pclk2Hz;
            IRQ = new GPIO();
            Reset();
        }

        public GPIO IRQ { get; }
        public long Size => 0x400;

        public void SetChannelMillivolts(int channel, double millivolts)
        {
            if (channel < 0 || channel >= MaxChannels) return;
            lock (sync)
            {
                rampActive[channel] = false;
                channelMv[channel] = Math.Max(0.0, Math.Min(VrefMv, millivolts));
            }
        }

        public void StartRamp(int channel, double startMv, double endMv, double durationUs)
        {
            if (channel < 0 || channel >= MaxChannels) return;
            lock (sync)
            {
                rampStartMv[channel] = startMv;
                rampEndMv[channel] = endMv;
                rampStartUs[channel] = machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds;
                rampDurationUs[channel] = Math.Max(1.0, durationUs);
                rampActive[channel] = true;
            }
        }

        public void Reset()
        {
            lock (sync)
            {
                sr = 0U; cr1 = 0U; cr2 = 0U;
                smpr1 = 0U; smpr2 = 0U;
                sqr1 = 0U; sqr2 = 0U; sqr3 = 0U;
                dr = 0U; ccr = 0U;
                converting = false;
                seqIndex = 0;
                convGen++;
                IRQ.Set(false);
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            lock (sync)
            {
                switch (offset)
                {
                    case 0x00: return sr;
                    case 0x04: return cr1;
                    case 0x08: return cr2;
                    case 0x0C: return smpr1;
                    case 0x10: return smpr2;
                    case 0x2C: return sqr1;
                    case 0x30: return sqr2;
                    case 0x34: return sqr3;
                    case 0x4C:
                        // RM0383 §11.12.1: reading DR clears EOC.
                        sr &= ~(1U << 1);
                        UpdateIrqLocked();
                        return dr;
                    case 0x304: return ccr;
                    default: return 0U;
                }
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            lock (sync)
            {
                switch (offset)
                {
                    case 0x00:
                        sr &= value; // rc_w0 flags
                        UpdateIrqLocked();
                        return;
                    case 0x04:
                        cr1 = value;
                        UpdateIrqLocked();
                        return;
                    case 0x08:
                        {
                            bool swstart = (value & (1U << 30)) != 0U;
                            cr2 = value & ~(1U << 30);
                            if ((cr2 & 1U) == 0U)
                            {
                                converting = false;
                                convGen++;
                                if (swstart)
                                {
                                    this.Log(LogLevel.Error, "ADC1: SWSTART while ADON=0 ignored (RM0383 §11.12.3)");
                                }
                                return;
                            }
                            if (swstart)
                            {
                                seqIndex = 0;
                                converting = true;
                                sr |= (1U << 4); // STRT
                                ScheduleNextLocked();
                            }
                            return;
                        }
                    case 0x0C: smpr1 = value; return;
                    case 0x10: smpr2 = value; return;
                    case 0x2C: sqr1 = value; return;
                    case 0x30: sqr2 = value; return;
                    case 0x34: sqr3 = value; return;
                    case 0x304: ccr = value; return;
                }
            }
        }

        private int SequenceLengthLocked() => (int)(((sqr1 >> 20) & 0xFU) + 1U);

        private int SequenceChannelLocked(int rank)
        {
            if (rank < 6) return (int)((sqr3 >> (rank * 5)) & 0x1FU);
            if (rank < 12) return (int)((sqr2 >> ((rank - 6) * 5)) & 0x1FU);
            return (int)((sqr1 >> ((rank - 12) * 5)) & 0x1FU);
        }

        private int SampleTimeCodeLocked(int ch)
        {
            if (ch <= 9) return (int)((smpr2 >> (ch * 3)) & 7U);
            if (ch <= 18) return (int)((smpr1 >> ((ch - 10) * 3)) & 7U);
            return 0;
        }

        private ulong ConversionTimeUsLocked(int ch)
        {
            uint preIdx = (ccr >> 16) & 3U;
            uint adcClk = pclk2Hz / ((preIdx + 1U) * 2U);
            int cycles = SampleCycles[SampleTimeCodeLocked(ch)] + 12;
            double us = (cycles * 1000000.0) / Math.Max(1U, adcClk);
            return Math.Max(1UL, (ulong)Math.Ceiling(us));
        }

        private double CurrentMvLocked(int ch)
        {
            if (ch < 0 || ch >= MaxChannels)
            {
                this.Log(LogLevel.Error, "ADC1: invalid channel {0}", ch);
                return 0.0;
            }
            if (rampActive[ch])
            {
                double nowUs = machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds;
                double t = (nowUs - rampStartUs[ch]) / rampDurationUs[ch];
                t = Math.Max(0.0, Math.Min(1.0, t));
                return rampStartMv[ch] + t * (rampEndMv[ch] - rampStartMv[ch]);
            }
            return channelMv[ch];
        }

        private void ScheduleNextLocked()
        {
            convGen++;
            ulong gen = convGen;
            int ch = SequenceChannelLocked(seqIndex);
            ulong delayUs = ConversionTimeUsLocked(ch);
            machine.ScheduleAction(TimeInterval.FromMicroseconds(delayUs), _ =>
            {
                lock (sync)
                {
                    if (gen != convGen || !converting || (cr2 & 1U) == 0U)
                    {
                        return;
                    }
                    int curCh = SequenceChannelLocked(seqIndex);
                    double mv = CurrentMvLocked(curCh);
                    int bits = 12 - (int)(((cr1 >> 24) & 3U) * 2U);
                    uint maxCode = (1U << bits) - 1U;
                    uint code = (uint)Math.Round(Math.Max(0.0, Math.Min(1.0, mv / VrefMv)) * maxCode);
                    dr = code;
                    sr |= (1U << 1); // EOC

                    bool dmaEn = (cr2 & (1U << 8)) != 0U;
                    if (dmaEn && dma != null)
                    {
                        // RM0383 Table 28: ADC1 uses DMA2 Channel 0 (P2M = dir 0).
                        if (dma.ServiceChannel(0, 0))
                        {
                            sr &= ~(1U << 1);
                        }
                    }

                    bool scan = (cr1 & (1U << 8)) != 0U;
                    bool cont = (cr2 & (1U << 1)) != 0U;
                    int seqLen = scan ? SequenceLengthLocked() : 1;
                    seqIndex++;
                    if (seqIndex >= seqLen)
                    {
                        seqIndex = 0;
                        if (!cont)
                        {
                            converting = false;
                        }
                    }

                    UpdateIrqLocked();
                    if (converting)
                    {
                        ScheduleNextLocked();
                    }
                }
            });
        }

        private void UpdateIrqLocked()
        {
            bool eocIrq = (cr1 & (1U << 5)) != 0U && (sr & (1U << 1)) != 0U;
            bool ovrIrq = (cr1 & (1U << 26)) != 0U && (sr & (1U << 5)) != 0U;
            IRQ.Set(eocIrq || ovrIrq);
        }
    }
}
