//
// Embr STM32G474 ADC1/ADC2 twin (RM0440 §21): DEEPPWD/ADVREGEN power-up,
// ADCAL calibration guard, ADEN/ADRDY, SQR1..2 scan, ADSTP stop, DMA request
// (DMAMUX), and millivolt / virtual-time ramp inputs.
//
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class EmbrStm32G4Adc : IDoubleWordPeripheral, IKnownSize
    {
        private const int MaxChannels = 19;
        private const double VrefMv = 3300.0;
        // RM0440 §21.4.12 sample half-cycles: 2.5, 6.5, 12.5, 24.5, 47.5, 92.5, 247.5, 640.5.
        private static readonly double[] SampleCycles = { 2.5, 6.5, 12.5, 24.5, 47.5, 92.5, 247.5, 640.5 };

        private readonly IMachine machine;
        private readonly uint hclkHz;
        private readonly object sync = new object();
        private readonly double[] channelMv = new double[MaxChannels];
        private readonly bool[] rampActive = new bool[MaxChannels];
        private readonly double[] rampStartMv = new double[MaxChannels];
        private readonly double[] rampEndMv = new double[MaxChannels];
        private readonly double[] rampStartUs = new double[MaxChannels];
        private readonly double[] rampDurationUs = new double[MaxChannels];

        private uint isr;
        private uint ier;
        private uint cr = 1U << 29; // DEEPPWD set at reset (RM0440 §21.7.3)
        private uint cfgr;
        private uint smpr1;
        private uint smpr2;
        private uint sqr1;
        private uint sqr2;
        private uint sqr3;
        private uint sqr4;
        private uint dr;
        private uint calfact;
        private uint ccr;

        private bool converting;
        private int seqIndex;
        private ulong convGen;

        public EmbrStm32G4Adc(IMachine machine, uint hclkHz = 170000000U)
        {
            this.machine = machine ?? throw new ArgumentNullException(nameof(machine));
            this.hclkHz = hclkHz;
            IRQ = new GPIO();
            DMARequest = new GPIO();
            Reset();
        }

        public GPIO IRQ { get; }
        public GPIO DMARequest { get; }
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
                isr = 0U; ier = 0U;
                cr = 1U << 29; // DEEPPWD=1
                cfgr = 0U; smpr1 = 0U; smpr2 = 0U;
                sqr1 = 0U; sqr2 = 0U; sqr3 = 0U; sqr4 = 0U;
                dr = 0U; calfact = 0U; ccr = 0U;
                converting = false;
                seqIndex = 0;
                convGen++;
                IRQ.Set(false);
                DMARequest.Set(false);
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            lock (sync)
            {
                switch (offset)
                {
                    case 0x00: return isr;
                    case 0x04: return ier;
                    case 0x08: return cr;
                    case 0x0C: return cfgr;
                    case 0x14: return smpr1;
                    case 0x18: return smpr2;
                    case 0x30: return sqr1;
                    case 0x34: return sqr2;
                    case 0x38: return sqr3;
                    case 0x3C: return sqr4;
                    case 0x40:
                        // RM0440 §21.7.1: reading DR clears EOC.
                        isr &= ~(1U << 2);
                        UpdateIrqLocked();
                        return dr;
                    case 0xB4: return calfact;
                    case 0x308: return ccr;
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
                        isr &= ~value; // rc_w1
                        UpdateIrqLocked();
                        return;
                    case 0x04:
                        ier = value;
                        UpdateIrqLocked();
                        return;
                    case 0x08:
                        WriteCrLocked(value);
                        return;
                    case 0x0C: cfgr = value; return;
                    case 0x14: smpr1 = value; return;
                    case 0x18: smpr2 = value; return;
                    case 0x30: sqr1 = value; return;
                    case 0x34: sqr2 = value; return;
                    case 0x38: sqr3 = value; return;
                    case 0x3C: sqr4 = value; return;
                    case 0xB4: calfact = value; return;
                    case 0x308: ccr = value; return;
                }
            }
        }

        private void WriteCrLocked(uint value)
        {
            // DEEPPWD (bit 29) and ADVREGEN (bit 28).
            if ((value & (1U << 29)) != 0U)
            {
                cr = 1U << 29;
                converting = false;
                convGen++;
                return;
            }
            cr &= ~(1U << 29);
            if ((value & (1U << 28)) != 0U) cr |= 1U << 28;
            else cr &= ~(1U << 28);

            // ADCALDIF (bit 30)
            if ((value & (1U << 30)) != 0U) cr |= 1U << 30;
            else cr &= ~(1U << 30);

            // ADCAL (bit 31): RM0440 §21.4.8 forbids ADCAL when ADEN=1 or ADVREGEN=0.
            if ((value & (1U << 31)) != 0U)
            {
                if ((cr & 1U) != 0U || (cr & (1U << 28)) == 0U)
                {
                    this.Log(LogLevel.Error, "G4 ADC: ADCAL with ADEN=1 or ADVREGEN=0 refused (RM0440 §21.4.8)");
                }
                else
                {
                    cr |= 1U << 31;
                    machine.ScheduleAction(TimeInterval.FromMicroseconds(5), _ =>
                    {
                        lock (sync)
                        {
                            cr &= ~(1U << 31);
                            calfact = 0x40U;
                        }
                    });
                }
            }

            // ADDIS (bit 1)
            if ((value & (1U << 1)) != 0U)
            {
                cr &= ~((1U << 0) | (1U << 1) | (1U << 2) | (1U << 4));
                converting = false;
                convGen++;
                return;
            }

            // ADEN (bit 0): RM0440 §21.4.9 requires ADVREGEN=1 and DEEPPWD=0.
            if ((value & 1U) != 0U && (cr & 1U) == 0U)
            {
                if ((cr & (1U << 28)) == 0U || (cr & (1U << 31)) != 0U)
                {
                    this.Log(LogLevel.Error, "G4 ADC: ADEN while ADVREGEN=0 or ADCAL=1 refused (RM0440 §21.4.9)");
                }
                else
                {
                    cr |= 1U;
                    isr |= 1U; // ADRDY
                    UpdateIrqLocked();
                }
            }

            // ADSTP (bit 4)
            if ((value & (1U << 4)) != 0U)
            {
                converting = false;
                convGen++;
                cr &= ~((1U << 2) | (1U << 4));
                return;
            }

            // ADSTART (bit 2)
            if ((value & (1U << 2)) != 0U)
            {
                if ((cr & 1U) == 0U)
                {
                    this.Log(LogLevel.Error, "G4 ADC: ADSTART while ADEN=0 refused (RM0440 §21.4.14)");
                }
                else
                {
                    cr |= 1U << 2;
                    seqIndex = 0;
                    converting = true;
                    ScheduleNextLocked();
                }
            }
        }

        private int SequenceLengthLocked() => (int)((sqr1 & 0xFU) + 1U);

        private int SequenceChannelLocked(int rank)
        {
            if (rank < 4) return (int)((sqr1 >> (6 + (rank * 6))) & 0x1FU);
            if (rank < 9) return (int)((sqr2 >> ((rank - 4) * 6)) & 0x1FU);
            if (rank < 14) return (int)((sqr3 >> ((rank - 9) * 6)) & 0x1FU);
            return (int)((sqr4 >> ((rank - 14) * 6)) & 0x1FU);
        }

        private int SampleTimeCodeLocked(int ch)
        {
            if (ch <= 9) return (int)((smpr1 >> (ch * 3)) & 7U);
            if (ch <= 18) return (int)((smpr2 >> ((ch - 10) * 3)) & 7U);
            return 0;
        }

        private ulong ConversionTimeUsLocked(int ch)
        {
            uint ckMode = (ccr >> 16) & 3U;
            uint div = ckMode == 1U ? 1U : ckMode == 2U ? 2U : 4U;
            uint adcClk = hclkHz / div;
            double cycles = SampleCycles[SampleTimeCodeLocked(ch)] + 12.5;
            double us = (cycles * 1000000.0) / Math.Max(1U, adcClk);
            return Math.Max(1UL, (ulong)Math.Ceiling(us));
        }

        private double CurrentMvLocked(int ch)
        {
            if (ch < 0 || ch >= MaxChannels)
            {
                this.Log(LogLevel.Error, "G4 ADC: invalid channel {0}", ch);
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
                    if (gen != convGen || !converting || (cr & 1U) == 0U)
                    {
                        return;
                    }
                    int curCh = SequenceChannelLocked(seqIndex);
                    double mv = CurrentMvLocked(curCh);
                    int bits = 12 - (int)(((cfgr >> 3) & 3U) * 2U);
                    uint maxCode = (1U << bits) - 1U;
                    dr = (uint)Math.Round(Math.Max(0.0, Math.Min(1.0, mv / VrefMv)) * maxCode);
                    isr |= (1U << 2); // EOC

                    if ((cfgr & 1U) != 0U) // DMAEN
                    {
                        DMARequest.Blink();
                    }

                    int seqLen = SequenceLengthLocked();
                    seqIndex++;
                    if (seqIndex >= seqLen)
                    {
                        seqIndex = 0;
                        isr |= (1U << 3); // EOS
                        if ((cfgr & (1U << 13)) == 0U) // CONT == 0
                        {
                            converting = false;
                            cr &= ~(1U << 2);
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
            IRQ.Set((isr & ier) != 0U);
        }
    }
}
