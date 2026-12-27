//
// Embr RP2350 twin: the always-on timer, POWMAN's registers from 0x50 to 0x88 (RP2350
// datasheet, 12.10). EmbrRp2350Powman passes them on.
//
// It counts one for every LPOSC_FREQ_KHZ cycles of the low-power oscillator, whose real rate
// the test picks: up to 20 % off on real chips. On the crystal it counts milliseconds, but
// that doesn't wake a dormant chip.
//
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrRp2350AonTimer : IPeripheral
    {
        public EmbrRp2350AonTimer(IMachine machine, uint lposcHz = 32768)
        {
            this.machine = machine;
            LposcHz = lposcHz;
        }

        // What the low-power oscillator really runs at. Set it before the start.
        public uint LposcHz { get; set; }

        public event Action AlarmRose;

        public bool CanWake => (timer & (Run | AlarmEnable)) == (Run | AlarmEnable) && (timer & UsingLposc) != 0;
        public bool IsRinging => (timer & AlarmFlag) != 0 && CanWake;

        // Always on: a reset of the chip's logic doesn't reach it.
        public void Reset() { }

        public uint Read(long reg)
        {
            switch(reg)
            {
            case FreqInt: return freqInt;
            case FreqFrac: return freqFrac;
            case ReadUpper: return (uint)(Now() >> 32);
            case ReadLower: return (uint)Now();
            case Control: return timer;
            default: return 0;
            }
        }

        // The bus has taken the password off, and an atomic alias into account.
        public void Write(long reg, uint value)
        {
            switch(reg)
            {
            case FreqInt:
            case FreqFrac:
                Hold();
                if(reg == FreqInt)
                {
                    freqInt = value;
                }
                else
                {
                    freqFrac = value;
                }
                break;
            case Set0: Hold(); count = Part(count, value, 48); break;
            case Set0 + 4: Hold(); count = Part(count, value, 32); break;
            case Set0 + 8: Hold(); count = Part(count, value, 16); break;
            case Set0 + 12: Hold(); count = Part(count, value, 0); break;
            case Alarm0: alarm = Part(alarm, value, 48); break;
            case Alarm0 + 4: alarm = Part(alarm, value, 32); break;
            case Alarm0 + 8: alarm = Part(alarm, value, 16); break;
            case Alarm0 + 12: alarm = Part(alarm, value, 0); break;
            case Control:
                Hold();
                var flag = timer & AlarmFlag & ~value; // Writing 1 clears it
                var use = (value & UseLposc) != 0 ? UsingLposc : (value & UseXosc) != 0 ? UsingXosc : timer & (UsingLposc | UsingXosc);
                timer = (value & (Run | AlarmEnable | PowerUp)) | flag | use;
                break;
            default: return;
            }
            Schedule();
        }

        private static ulong Part(ulong all, uint value, int shift) =>
            (all & ~(0xFFFFUL << shift)) | ((ulong)(value & 0xFFFF) << shift);

        private double TicksPerUs => (timer & UsingLposc) != 0
            ? LposcHz / ((freqInt + freqFrac / 65536.0) * 1e6) : 0.001;

        private double PassedTicks => (timer & Run) != 0
            ? (machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds - anchorUs) * TicksPerUs : 0;

        private ulong Now() => count + (ulong)(fraction + PassedTicks);

        private void Hold()
        {
            var all = fraction + PassedTicks;
            count += (ulong)all;
            fraction = all - Math.Floor(all);
            anchorUs = machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds;
        }

        private void Schedule()
        {
            var mine = ++generation;
            if((timer & (Run | AlarmEnable)) != (Run | AlarmEnable) || (timer & AlarmFlag) != 0)
            {
                return;
            }
            var ticks = alarm > count ? alarm - count - fraction : 0;
            var us = (ulong)Math.Ceiling(Math.Max(0, ticks / TicksPerUs - (machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds - anchorUs)));
            machine.ScheduleAction(TimeInterval.FromMicroseconds(Math.Max(1, us)), _ =>
            {
                if(mine == generation)
                {
                    timer |= AlarmFlag;
                    AlarmRose?.Invoke();
                }
            });
        }

        public const long First = 0x50, Control = 0x88;
        private const long FreqInt = 0x50, FreqFrac = 0x54, Set0 = 0x60, ReadUpper = 0x70, ReadLower = 0x74, Alarm0 = 0x78;
        private const uint Run = 1U << 1, AlarmEnable = 1U << 4, PowerUp = 1U << 5, AlarmFlag = 1U << 6;
        private const uint UseLposc = 1U << 8, UseXosc = 1U << 9, UsingXosc = 1U << 16, UsingLposc = 1U << 17;

        private readonly IMachine machine;
        private uint freqInt = 32, freqFrac = 0xC49C, timer;
        private ulong count, alarm, generation;
        private double fraction, anchorUs;
    }
}
