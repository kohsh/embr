//
// Embr ESP32-P4/S3 twin: one general-purpose timer of a timer group (T0/T1).
//
// Written from the technical reference manuals' "Timer Group" chapters: a 54-bit
// counter behind a 16-bit prescaler, counting up or down; UPDATE copies it to
// LO/HI, LOAD sets it from LOADLO/LOADHI. The alarm fires when the counter gets to
// the alarm value or is already past it, reloads the counter if AUTORELOAD is set,
// and then clears ALARM_EN.
//
// The source clock is the crystal, or APB on the ESP32-S3 with USE_XTAL clear. The
// ESP32-P4 selects its source in HP_SYS_CLKRST; only the crystal is modelled there.
//
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.Timers;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrEspTimgCounter
    {
        public EmbrEspTimgCounter(IMachine machine, uint xtalHz, uint apbHz, Action onAlarm)
        {
            this.machine = machine;
            clock = new EmbrEspPausableClock(machine);
            this.xtalHz = xtalHz;
            this.apbHz = apbHz;
            this.onAlarm = onAlarm;
            // When the alarm is due: one timer, set again at each write. A new ScheduleAction at each
            // write would stay in Renode's clock until its time.
            due = new LimitTimer(machine.ClockSource, (long)NsPerSecond, null, "timg-alarm", 1, Direction.Descending,
                enabled: false, workMode: WorkMode.OneShot, eventEnabled: true, autoUpdate: true);
            due.LimitReached += Due;
            Reset();
        }

        public void Reset()
        {
            lock(sync)
            {
                due.Enabled = false;
                config = ResetConfig;
                anchorCount = 0;
                anchorNs = NowNs();
                captured = alarm = load = 0;
            }
        }

        public uint Read(long offset)
        {
            lock(sync)
            {
                switch(offset)
                {
                case Config: return config;
                case Lo: return (uint)captured;
                case Hi: return (uint)(captured >> 32);
                case AlarmLo: return (uint)alarm;
                case AlarmHi: return (uint)(alarm >> 32);
                case LoadLo: return (uint)load;
                case LoadHi: return (uint)(load >> 32);
                default: return 0;   // UPDATE is done at once
                }
            }
        }

        public void Write(long offset, uint value)
        {
            lock(sync)
            {
                switch(offset)
                {
                case Config:
                    Anchor(Count());
                    config = value & ~DivcntRst;
                    break;
                case Update:
                    captured = Count();
                    return;
                case AlarmLo:
                    alarm = (alarm & ~0xFFFFFFFFUL) | value;
                    break;
                case AlarmHi:
                    alarm = (alarm & 0xFFFFFFFFUL) | ((ulong)(value & 0x3FFFFF) << 32);
                    break;
                case LoadLo:
                    load = (load & ~0xFFFFFFFFUL) | value;
                    return;
                case LoadHi:
                    load = (load & 0xFFFFFFFFUL) | ((ulong)(value & 0x3FFFFF) << 32);
                    return;
                case Load:
                    Anchor(load);
                    break;
                default:
                    return;
                }
                Schedule();
            }
        }

        public void Freeze()
        {
            lock(sync)
            {
                clock.Freeze();
                due.Enabled = false;
            }
        }

        public void Thaw()
        {
            lock(sync)
            {
                clock.Thaw();
                Schedule();
            }
        }

        private void Schedule()
        {
            due.Enabled = false;
            if((config & Enable) == 0 || (config & AlarmEnable) == 0)
            {
                return;
            }
            var ahead = (config & Increase) != 0 ? alarm - Count() : Count() - alarm;
            ahead &= Mask;
            // More than half the range ahead is behind: due at once.
            var ticks = ahead > Mask / 2 ? 0 : ahead;
            // Rounded up, so that the counter has got there when the alarm comes.
            var ns = (ticks * NsPerSecond + Hz - 1) / Hz;
            due.Limit = Math.Max(1UL, (ulong)ns);
            due.ResetValue();
            due.Enabled = true;
        }

        private void Due()
        {
            lock(sync)
            {
                config &= ~AlarmEnable;
                if((config & AutoReload) != 0)
                {
                    Anchor(load);
                }
            }
            onAlarm();
        }

        private void Anchor(ulong count)
        {
            anchorCount = count & Mask;
            anchorNs = NowNs();
        }

        private ulong Count()
        {
            if((config & Enable) == 0)
            {
                return anchorCount;
            }
            var ticks = (ulong)((UInt128)(NowNs() - anchorNs) * Hz / NsPerSecond);
            return ((config & Increase) != 0 ? anchorCount + ticks : anchorCount - ticks) & Mask;
        }

        private ulong NowNs() => clock.Ns;

        // The divider's 0 means 65536; 1 counts as 2.
        private uint Divider
        {
            get
            {
                var d = (config >> 13) & 0xFFFF;
                return d == 0 ? 65536U : Math.Max(2U, d);
            }
        }

        private uint Hz => (apbHz != 0 && (config & UseXtal) == 0 ? apbHz : xtalHz) / Divider;

        public const long Size = 0x24;
        private const long Config = 0x00, Lo = 0x04, Hi = 0x08, Update = 0x0C;
        private const long AlarmLo = 0x10, AlarmHi = 0x14, LoadLo = 0x18, LoadHi = 0x1C, Load = 0x20;
        private const uint UseXtal = 1U << 9, AlarmEnable = 1U << 10, DivcntRst = 1U << 12;
        private const uint AutoReload = 1U << 29, Increase = 1U << 30, Enable = 1U << 31;
        private const uint ResetConfig = AutoReload | Increase | (1U << 13);
        private const ulong Mask = (1UL << 54) - 1;
        private const ulong NsPerSecond = 1000000000UL;

        private readonly IMachine machine;
        private readonly EmbrEspPausableClock clock;
        private readonly uint xtalHz;
        private readonly uint apbHz;
        private readonly Action onAlarm;
        private readonly object sync = new object();
        private uint config;
        private readonly LimitTimer due;
        private ulong anchorCount, anchorNs, captured, alarm, load;
    }
}
