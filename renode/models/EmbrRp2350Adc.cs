//
// Embr RP2350 ADC twin (RP2350 Datasheet §12.4): single-shot (START_ONCE),
// free-running round-robin (START_MANY + RROBIN), 8-entry FIFO, DMA DREQ_ADC
// (48), ADC_IRQ_FIFO, 4-way atomic aliases, and millivolt / ramp inputs.
//
using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class EmbrRp2350Adc : IDoubleWordPeripheral, IKnownSize
    {
        private const int MaxChannels = 8;
        private const int FifoDepth = 8;
        private const uint DreqAdc = 48;
        private const double VrefMv = 3300.0;

        private readonly IMachine machine;
        private readonly EmbrRp2350Dma dma;
        private readonly object sync = new object();
        private readonly Queue<uint> fifo = new Queue<uint>();
        private readonly double[] channelMv = new double[MaxChannels];
        private readonly bool[] rampActive = new bool[MaxChannels];
        private readonly double[] rampStartMv = new double[MaxChannels];
        private readonly double[] rampEndMv = new double[MaxChannels];
        private readonly double[] rampStartUs = new double[MaxChannels];
        private readonly double[] rampDurationUs = new double[MaxChannels];

        private uint cs;
        private uint result;
        private uint fcs;
        private uint div;
        private uint inte;
        private uint intf;
        private bool busy;
        private ulong convGen;

        public EmbrRp2350Adc(IMachine machine, EmbrRp2350Dma dma = null)
        {
            this.machine = machine ?? throw new ArgumentNullException(nameof(machine));
            this.dma = dma;
            IRQ = new GPIO();
            if (dma != null)
            {
                dma.AddRequest(DreqAdc, () => (fcs & (1U << 3)) != 0U && fifo.Count > 0);
            }
            Reset();
        }

        public GPIO IRQ { get; }
        public long Size => 0x4000;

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
                cs = 0U; result = 0U; fcs = 0U; div = 0U;
                inte = 0U; intf = 0U;
                busy = false;
                convGen++;
                fifo.Clear();
                IRQ.Set(false);
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            long regOff = offset & 0xFFFL;
            lock (sync)
            {
                switch (regOff)
                {
                    case 0x00: // CS: READY (bit 8) is 1 when enabled and not busy
                        {
                            uint rdy = ((cs & 1U) != 0U && !busy) ? (1U << 8) : 0U;
                            return (cs & ~(1U << 8)) | rdy;
                        }
                    case 0x04: return result;
                    case 0x08: // FCS
                        {
                            uint status = (fcs & 0x0F000F0FU);
                            if (fifo.Count == 0) status |= 1U << 8; // EMPTY
                            if (fifo.Count >= FifoDepth) status |= 1U << 9; // FULL
                            status |= ((uint)Math.Min(fifo.Count, 15) & 0xFU) << 16; // LEVEL
                            return status;
                        }
                    case 0x0C: // FIFO
                        {
                            uint v = 0U;
                            if (fifo.Count > 0)
                            {
                                v = fifo.Dequeue();
                            }
                            else
                            {
                                fcs |= 1U << 10; // UNDER
                            }
                            UpdateIrqLocked();
                            return v;
                        }
                    case 0x10: return div;
                    case 0x14: return FifoIntrLocked() ? 1U : 0U;
                    case 0x18: return inte;
                    case 0x1C: return intf;
                    case 0x20: return ((FifoIntrLocked() ? 1U : 0U) | intf) & inte;
                    default: return 0U;
                }
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            lock (sync)
            {
                long regOff = offset & 0xFFFL;
                switch (regOff)
                {
                    case 0x00: // CS
                        {
                            uint next = Rp2350BusAlias.ApplyWrite(cs, offset, value, out _);
                            bool startOnce = (next & (1U << 2)) != 0U;
                            bool startMany = (next & (1U << 3)) != 0U;
                            cs = next & ~(1U << 2); // START_ONCE is self-clearing
                            if ((cs & 1U) == 0U)
                            {
                                if (startOnce || startMany)
                                {
                                    this.Log(LogLevel.Error, "RP2350 ADC: START while CS.EN=0 ignored (Datasheet §12.4.7)");
                                }
                                busy = false;
                                convGen++;
                                return;
                            }
                            if (startOnce)
                            {
                                busy = true;
                                ScheduleConversionLocked(false);
                            }
                            else if (startMany && !busy)
                            {
                                busy = true;
                                ScheduleConversionLocked(true);
                            }
                            else if (!startMany && busy)
                            {
                                busy = false;
                                convGen++;
                            }
                            return;
                        }
                    case 0x08: // FCS (UNDER bit 10, OVER bit 11 are WC)
                        {
                            uint wc = value & ((1U << 10) | (1U << 11));
                            uint rw = Rp2350BusAlias.ApplyWrite(fcs & ~((1U << 10) | (1U << 11)), offset, value & ~wc, out _);
                            fcs = (rw & 0x0F00000FU) | ((fcs & ((1U << 10) | (1U << 11))) & ~wc);
                            UpdateIrqLocked();
                            return;
                        }
                    case 0x10:
                        div = Rp2350BusAlias.ApplyWrite(div, offset, value, out _);
                        return;
                    case 0x18:
                        inte = Rp2350BusAlias.ApplyWrite(inte, offset, value, out _);
                        UpdateIrqLocked();
                        return;
                    case 0x1C:
                        intf = Rp2350BusAlias.ApplyWrite(intf, offset, value, out _);
                        UpdateIrqLocked();
                        return;
                }
            }
        }

        private ulong ConversionPeriodUsLocked()
        {
            uint intDiv = (div >> 8) & 0xFFFFU;
            uint cycles = Math.Max(96U, intDiv);
            return Math.Max(2UL, (cycles + 47UL) / 48UL);
        }

        private double CurrentMvLocked(int ch)
        {
            if (ch < 0 || ch >= MaxChannels) return 0.0;
            if (rampActive[ch])
            {
                double nowUs = machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds;
                double t = (nowUs - rampStartUs[ch]) / rampDurationUs[ch];
                t = Math.Max(0.0, Math.Min(1.0, t));
                return rampStartMv[ch] + t * (rampEndMv[ch] - rampStartMv[ch]);
            }
            return channelMv[ch];
        }

        private void AdvanceRoundRobinLocked()
        {
            uint rrobin = (cs >> 16) & 0x1FFU;
            if (rrobin == 0U) return;
            uint cur = (cs >> 12) & 0x7U;
            for (uint step = 1U; step <= 8U; step++)
            {
                uint cand = (cur + step) & 0x7U;
                if ((rrobin & (1U << (int)cand)) != 0U)
                {
                    cs = (cs & ~(0x7U << 12)) | (cand << 12);
                    return;
                }
            }
        }

        private void ScheduleConversionLocked(bool continuous)
        {
            convGen++;
            ulong gen = convGen;
            ulong delayUs = ConversionPeriodUsLocked();
            machine.ScheduleAction(TimeInterval.FromMicroseconds(delayUs), _ =>
            {
                lock (sync)
                {
                    if (gen != convGen || (cs & 1U) == 0U)
                    {
                        return;
                    }
                    int ch = (int)((cs >> 12) & 0x7U);
                    double mv = CurrentMvLocked(ch);
                    uint code = (uint)Math.Round(Math.Max(0.0, Math.Min(1.0, mv / VrefMv)) * 4095.0);
                    result = code & 0xFFFU;

                    if ((fcs & 1U) != 0U) // FCS.EN
                    {
                        uint sample = ((fcs & (1U << 1)) != 0U) ? (result >> 4) : result;
                        if (fifo.Count < FifoDepth)
                        {
                            fifo.Enqueue(sample);
                        }
                        else
                        {
                            fcs |= 1U << 11; // OVER
                        }
                        if ((fcs & (1U << 3)) != 0U && dma != null) // DREQ_EN
                        {
                            dma.Service(DreqAdc);
                        }
                    }

                    AdvanceRoundRobinLocked();

                    bool keepRunning = continuous && (cs & (1U << 3)) != 0U;
                    if (!keepRunning)
                    {
                        busy = false;
                    }
                    UpdateIrqLocked();
                    if (keepRunning)
                    {
                        ScheduleConversionLocked(true);
                    }
                }
            });
        }

        private bool FifoIntrLocked()
        {
            int thresh = (int)((fcs >> 24) & 0xFU);
            return thresh > 0 && fifo.Count >= thresh;
        }

        private void UpdateIrqLocked()
        {
            uint ints = ((FifoIntrLocked() ? 1U : 0U) | intf) & inte;
            IRQ.Set(ints != 0U);
        }
    }
}
