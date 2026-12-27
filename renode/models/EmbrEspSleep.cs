//
// Embr ESP twins: light sleep, what the ESP32-P4's PMU and the ESP32-S3's RTC_CNTL share.
//
//  - EmbrEspPausableClock: virtual time without the times in which the chip slept, for the
//    models of what stands still then.
//  - IEmbrEspStandsStill: such a model. The systimer, the timer groups with their watchdogs,
//    and the RTC watchdog if the program has said so (WDT_PAUSE_IN_SLP).
//  - IEmbrEspWakePins: the pins, some of which may wake the chip.
//  - EmbrEspSleep: the RTC's timer, which goes on at the slow clock's real rate, and a sleep:
//    it halts the cores and the clocks until the timer or a pin, or refuses if one of them is
//    there already. A sleep that nothing can end is an error in Renode's log.
//
using System;
using System.Collections.Generic;
using System.Linq;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.CPU;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public interface IEmbrEspStandsStill : IPeripheral
    {
        void Freeze();
        void Thaw();
    }

    public interface IEmbrEspWakePins : IPeripheral
    {
        event Action PadChanged;
        bool IsWakePinActive { get; }
        bool HasWakePin { get; }
    }

    public sealed class EmbrEspPausableClock
    {
        public EmbrEspPausableClock(IMachine machine)
        {
            this.machine = machine;
        }

        public ulong Ns => (frozenAt ?? RealNs) - stoodNs;
        public double Seconds => Ns / 1e9;
        public bool IsFrozen => frozenAt.HasValue;

        public void Freeze()
        {
            frozenAt = frozenAt ?? RealNs;
        }

        public void Thaw()
        {
            if(frozenAt.HasValue)
            {
                stoodNs += RealNs - frozenAt.Value;
                frozenAt = null;
            }
        }

        private ulong RealNs => (ulong)machine.ElapsedVirtualTime.TimeElapsed.TotalNanoseconds;

        private readonly IMachine machine;
        private ulong stoodNs;
        private ulong? frozenAt;
    }

    public sealed class EmbrEspSleep
    {
        public EmbrEspSleep(IMachine machine, IPeripheral owner, uint timerBit, uint pinBit, Action<uint> onWake, Action<uint> onReject)
        {
            this.machine = machine;
            this.owner = owner;
            this.timerBit = timerBit;
            this.pinBit = pinBit;
            this.onWake = onWake;
            this.onReject = onReject;
        }

        // What the slow clock really runs at. Set it before the start.
        public uint SlowHz { get; set; }

        // From what wakes it until the program goes on.
        public uint WakeUs { get; set; } = 200;

        public ulong Ticks => (ulong)(machine.ElapsedVirtualTime.TimeElapsed.TotalSeconds * SlowHz);

        public void Reset()
        {
            generation++;
            alarm = null;
            bRang = bAsleep = false;
        }

        // The timer's target, or none.
        public void SetAlarm(ulong? ticks)
        {
            var mine = ++generation;
            alarm = ticks;
            bRang = false;
            if(!ticks.HasValue)
            {
                return;
            }
            var us = Math.Max(1.0, Math.Ceiling((ticks.Value - (double)Ticks) * 1e6 / SlowHz));
            machine.ScheduleAction(TimeInterval.FromMicroseconds((ulong)us), _ =>
            {
                if(mine == generation)
                {
                    bRang = true;
                    Look();
                }
            });
        }

        public void Request(uint wakeEnable, uint rejectEnable)
        {
            if(pins == null)
            {
                pins = machine.GetPeripheralsOfType<IEmbrEspWakePins>().First();
                pins.PadChanged += Look;
                still = machine.GetPeripheralsOfType<IEmbrEspStandsStill>().ToList();
            }
            enabled = wakeEnable;
            if((Active() & rejectEnable) != 0)
            {
                onReject(Active() & rejectEnable);
                return;
            }
            if(!((enabled & timerBit) != 0 && alarm.HasValue && !bRang) && !((enabled & pinBit) != 0 && pins.HasWakePin))
            {
                owner.Log(LogLevel.Error, "WRONG, nothing will wake it");
            }
            bAsleep = true;
            owner.Log(LogLevel.Info, "stopped at {0} us", NowUs());
            foreach(var model in still)
            {
                model.Freeze();
            }
            halted = machine.SystemBus.GetCPUs().OfType<BaseCPU>().Where(cpu => !cpu.IsHalted).ToList();
            foreach(var cpu in halted)
            {
                cpu.IsHalted = true;
            }
            Look();
        }

        private uint Active()
        {
            return enabled & ((bRang ? timerBit : 0U) | (pins.IsWakePinActive ? pinBit : 0U));
        }

        private void Look()
        {
            if(!bAsleep || Active() == 0)
            {
                return;
            }
            bAsleep = false;
            var cause = Active();
            machine.ScheduleAction(TimeInterval.FromMicroseconds(Math.Max(1U, WakeUs)), _ =>
            {
                onWake(cause);
                foreach(var model in still)
                {
                    model.Thaw();
                }
                owner.Log(LogLevel.Info, "woke at {0} us", NowUs());
                foreach(var cpu in halted)
                {
                    cpu.IsHalted = false;
                }
            });
        }

        private ulong NowUs() => (ulong)machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds;

        private readonly IMachine machine;
        private readonly IPeripheral owner;
        private readonly uint timerBit, pinBit;
        private readonly Action<uint> onWake, onReject;
        private IEmbrEspWakePins pins;
        private List<IEmbrEspStandsStill> still;
        private List<BaseCPU> halted = new List<BaseCPU>();
        private ulong? alarm;
        private bool bRang, bAsleep;
        private uint enabled;
        private ulong generation;
    }
}
