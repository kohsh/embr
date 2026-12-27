//
// Embr ESP32-P4 & ESP32-S3 SAR ADC twin (ESP32-P4 TRM / ESP32-S3 TRM §39):
//  - RTC oneshot window mounted inside LP_ADC (P4: lpaon+0x17000) or SENS
//    (S3: peri2+0x400): MEAS1_CTRL2 (+0x0C) and MEAS2_CTRL2 (+0x30).
//  - Digital controller window mounted inside ADC (P4: peri1c+0x7000) or
//    APB_SARADC (S3: peri5b+0x0): pattern table SAR1/SAR2_PATT_TAB1..4,
//    CTRL2.TIMER_EN/TIMER_TARGET, SAR1/SAR2_DATA_STATUS, INT_ENA/RAW/ST/CLR.
//  - Exposes SetChannelMillivolts(unit, channel, mV) and StartRamp(...) for
//    twin.py tests.
//
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrEspAdc : IDoubleWordPeripheral, IKnownSize
    {
        private const int MaxUnits = 2;
        private const int MaxChannels = 10;
        private const double VrefMv = 3300.0;

        private readonly IMachine machine;
        private readonly bool s3;
        private readonly object sync = new object();
        private readonly uint[] digiRegs = new uint[0x100 / 4];
        private readonly uint[] rtcRegs = new uint[0x40 / 4];
        private readonly double[,] channelMv = new double[MaxUnits, MaxChannels];
        private readonly bool[,] rampActive = new bool[MaxUnits, MaxChannels];
        private readonly double[,] rampStartMv = new double[MaxUnits, MaxChannels];
        private readonly double[,] rampEndMv = new double[MaxUnits, MaxChannels];
        private readonly double[,] rampStartUs = new double[MaxUnits, MaxChannels];
        private readonly double[,] rampDurationUs = new double[MaxUnits, MaxChannels];

        private readonly long intEnaOff;
        private readonly long intRawOff;
        private readonly long intStOff;
        private readonly long intClrOff;
        private readonly long sar2DataOff;
        private uint intRaw;
        private int pattIdx;
        private ulong timerGen;

        public EmbrEspAdc(
            IMachine machine,
            EmbrEspRegs rtcParent,
            long rtcOffset,
            bool s3 = false)
        {
            this.machine = machine ?? throw new ArgumentNullException(nameof(machine));
            this.s3 = s3;
            intEnaOff = s3 ? 0x5C : 0x50;
            intRawOff = s3 ? 0x60 : 0x54;
            intStOff = s3 ? 0x64 : 0x58;
            intClrOff = s3 ? 0x68 : 0x5C;
            sar2DataOff = s3 ? 0x78 : 0x64;
            IRQ = new GPIO();
            RtcWindow = new RtcSubWindow(this);
            rtcParent?.Mount(rtcOffset, RtcWindow);
            Reset();
        }

        public GPIO IRQ { get; }
        public long Size => 0x100;
        public IDoubleWordPeripheral RtcWindow { get; }

        /// <summary>Sets input voltage on ADC unit (1 or 2) channel in millivolts.</summary>
        public void SetChannelMillivolts(int unit, int channel, double millivolts)
        {
            int u = unit - 1;
            if (u < 0 || u >= MaxUnits || channel < 0 || channel >= MaxChannels) return;
            lock (sync)
            {
                rampActive[u, channel] = false;
                channelMv[u, channel] = Math.Max(0.0, Math.Min(VrefMv, millivolts));
            }
        }

        public void StartRamp(int unit, int channel, double startMv, double endMv, double durationUs)
        {
            int u = unit - 1;
            if (u < 0 || u >= MaxUnits || channel < 0 || channel >= MaxChannels) return;
            lock (sync)
            {
                rampStartMv[u, channel] = startMv;
                rampEndMv[u, channel] = endMv;
                rampStartUs[u, channel] = machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds;
                rampDurationUs[u, channel] = Math.Max(1.0, durationUs);
                rampActive[u, channel] = true;
            }
        }

        public void Reset()
        {
            lock (sync)
            {
                Array.Clear(digiRegs, 0, digiRegs.Length);
                Array.Clear(rtcRegs, 0, rtcRegs.Length);
                intRaw = 0U;
                pattIdx = 0;
                timerGen++;
                IRQ.Set(false);
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            offset &= ~3L;
            if (offset < 0 || offset >= Size) return 0U;
            lock (sync)
            {
                if (offset == intRawOff) return intRaw;
                if (offset == intStOff) return intRaw & digiRegs[intEnaOff / 4];
                return digiRegs[offset / 4];
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            offset &= ~3L;
            if (offset < 0 || offset >= Size) return;
            lock (sync)
            {
                if (offset == intClrOff)
                {
                    intRaw &= ~value;
                    UpdateIrqLocked();
                    return;
                }
                if (offset == intRawOff || offset == intStOff)
                {
                    return;
                }
                uint prev = digiRegs[offset / 4];
                digiRegs[offset / 4] = value;

                if (offset == 0x00) // CTRL
                {
                    uint clr1 = s3 ? (1U << 23) : (1U << 22);
                    uint clr2 = s3 ? (1U << 24) : (1U << 23);
                    if ((value & (clr1 | clr2)) != 0U)
                    {
                        pattIdx = 0;
                    }
                }
                else if (offset == 0x04) // CTRL2
                {
                    bool wasEn = (prev & (1U << 24)) != 0U;
                    bool nowEn = (value & (1U << 24)) != 0U;
                    if (!wasEn && nowEn)
                    {
                        ScheduleDigiLocked();
                    }
                    else if (wasEn && !nowEn)
                    {
                        timerGen++;
                    }
                }
                else if (offset == intEnaOff)
                {
                    UpdateIrqLocked();
                }
            }
        }

        private uint ReadRtc(long offset)
        {
            offset &= ~3L;
            if (offset < 0 || offset >= 0x40) return 0U;
            lock (sync)
            {
                return rtcRegs[offset / 4];
            }
        }

        private void WriteRtc(long offset, uint value)
        {
            offset &= ~3L;
            if (offset < 0 || offset >= 0x40) return;
            lock (sync)
            {
                uint prev = rtcRegs[offset / 4];
                rtcRegs[offset / 4] = value;
                if (offset == 0x0C || offset == 0x30) // MEAS1_CTRL2 / MEAS2_CTRL2
                {
                    bool risingStart = (prev & (1U << 17)) == 0U && (value & (1U << 17)) != 0U;
                    if (risingStart)
                    {
                        int u = (offset == 0x0C) ? 0 : 1;
                        uint padMask = (value >> 19) & 0xFFFU;
                        // No pad: the calibration measures the converter's own ground.
                        uint code = 0U;
                        if (padMask != 0U)
                        {
                            int ch = 0;
                            while ((padMask & (1U << ch)) == 0U) ch++;
                            // ESP32-P4 ADC2 en_pad shifts channel by +2 (hal/adc_ll.h).
                            if (!s3 && u == 1 && ch >= 2) ch -= 2;
                            code = SampleCodeLocked(u, ch);
                        }
                        rtcRegs[offset / 4] = (value & ~0x1FFFFU) | (1U << 16) | (code & 0xFFFU);
                    }
                }
            }
        }

        private uint SampleCodeLocked(int unitIdx, int ch)
        {
            if (unitIdx < 0 || unitIdx >= MaxUnits || ch < 0 || ch >= MaxChannels)
            {
                return 0U;
            }
            double mv;
            if (rampActive[unitIdx, ch])
            {
                double nowUs = machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds;
                double t = (nowUs - rampStartUs[unitIdx, ch]) / rampDurationUs[unitIdx, ch];
                t = Math.Max(0.0, Math.Min(1.0, t));
                mv = rampStartMv[unitIdx, ch] + t * (rampEndMv[unitIdx, ch] - rampStartMv[unitIdx, ch]);
            }
            else
            {
                mv = channelMv[unitIdx, ch];
            }
            return (uint)Math.Round(Math.Max(0.0, Math.Min(1.0, mv / VrefMv)) * 4095.0);
        }

        private void ScheduleDigiLocked()
        {
            timerGen++;
            ulong gen = timerGen;
            uint target = (digiRegs[0x04 / 4] >> 12) & 0xFFFU;
            ulong delayUs = Math.Max(10UL, (ulong)(target / 4U));
            machine.ScheduleAction(TimeInterval.FromMicroseconds(delayUs), _ =>
            {
                lock (sync)
                {
                    if (gen != timerGen || (digiRegs[0x04 / 4] & (1U << 24)) == 0U)
                    {
                        return;
                    }
                    uint ctrl = digiRegs[0x00 / 4];
                    bool sar2 = ((ctrl >> (s3 ? 5 : 4)) & 1U) != 0U;
                    int u = sar2 ? 1 : 0;
                    int lenShift = sar2 ? (s3 ? 19 : 18) : (s3 ? 15 : 14);
                    int pattLen = (int)(((ctrl >> lenShift) & 0xFU) + 1U);
                    if (pattIdx >= pattLen) pattIdx = 0;

                    long tabBase = sar2 ? 0x28 : 0x18;
                    uint tab = digiRegs[(tabBase + (pattIdx / 4) * 4) / 4];
                    int shift = 18 - ((pattIdx % 4) * 6);
                    uint entry = (tab >> shift) & 0x3FU;
                    int ch = (int)((entry >> 2) & 0xFU);
                    if (!s3 && sar2 && ch >= 2) ch -= 2;

                    uint code = SampleCodeLocked(u, ch);
                    if (sar2)
                    {
                        digiRegs[sar2DataOff / 4] = code & 0xFFFU;
                        intRaw |= 1U << 30;
                    }
                    else
                    {
                        digiRegs[0x40 / 4] = code & 0xFFFU;
                        intRaw |= 1U << 31;
                    }

                    pattIdx = (pattIdx + 1) % pattLen;
                    UpdateIrqLocked();
                    ScheduleDigiLocked();
                }
            });
        }

        private void UpdateIrqLocked()
        {
            IRQ.Set((intRaw & digiRegs[intEnaOff / 4]) != 0U);
        }

        private sealed class RtcSubWindow : IDoubleWordPeripheral, IKnownSize
        {
            private readonly EmbrEspAdc owner;
            public RtcSubWindow(EmbrEspAdc owner) { this.owner = owner; }
            public long Size => 0x40;
            public void Reset() { }
            public uint ReadDoubleWord(long offset) => owner.ReadRtc(offset);
            public void WriteDoubleWord(long offset, uint value) => owner.WriteRtc(offset, value);
        }
    }
}
