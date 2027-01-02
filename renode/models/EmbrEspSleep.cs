//
// Embr ESP twins: light and deep sleep, what the ESP32-P4's PMU and the ESP32-S3's RTC_CNTL share.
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
// In deep sleep the RAM is overwritten with noise, but for the RTC's own, and waking is a
// reset. The EXT1 pins can end that: the RTC compares them with a level itself.
//
using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.CPU;
using Antmicro.Renode.Peripherals.Timers;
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
        bool GetPin(int number);
        void SetPin(int number, bool value);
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

    // The chip's always-on domain, which has the registers.
    public interface IEmbrEspSleeper : IPeripheral
    {
        uint Peek(long offset);
        void SetWokenPins(uint pins);
        void EndDeepSleep();
    }

    // What differs between the chips.
    public struct EmbrEspSleepParts
    {
        public uint TimerBit, PinBit, ExtBit;   // In the masks of what wakes and what refuses
        public long ExtSelect, ExtLevel;        // The EXT1 pins, and which of them wake by a high level
        public bool IsOneLevel;                 // Bit 31 is the level of all of them
        public long ExtStatus;                  // Which of them woke it
        public ulong[] Ram;                     // What loses its power: address, size, ...
    }

    public sealed class EmbrEspSleep
    {
        public EmbrEspSleep(IMachine machine, IEmbrEspSleeper owner, EmbrEspSleepParts parts, Action<uint> onWake, Action<uint> onReject)
        {
            this.machine = machine;
            this.owner = owner;
            this.parts = parts;
            timerBit = parts.TimerBit;
            pinBit = parts.PinBit;
            this.onWake = onWake;
            this.onReject = onReject;
            // When the timer's target comes: one timer, set again at each sleep. A new ScheduleAction
            // at each would stay in Renode's clock until its time, also after a pin woke the chip.
            ring = new LimitTimer(machine.ClockSource, 1000000, null, "sleep-alarm", 1, Direction.Descending,
                enabled: false, workMode: WorkMode.OneShot, eventEnabled: true, autoUpdate: true);
            ring.LimitReached += () =>
            {
                bRang = true;
                Look();
            };
        }

        // What the slow clock really runs at. Set it before the start.
        public uint SlowHz { get; set; }

        // From what wakes it until the program goes on.
        public uint WakeUs { get; set; } = 200;

        // How long after a deep sleep began somebody presses its first pin; 0: nobody.
        public uint PressUs { get; set; }

        public ulong Ticks => (ulong)(machine.ElapsedVirtualTime.TimeElapsed.TotalSeconds * SlowHz);

        public void Reset()
        {
            ring.Enabled = false;
            alarm = null;
            bRang = bAsleep = false;
        }

        // BaseCPU.IsHalted = false spawns a new host thread (StartCPUThread) without waiting for
        // it to enter CpuThreadBody and set TimeHandle.SinkSideActive. Returning before it does
        // lets MasterTimeSource.InnerExecute reach WaitUntilDone with Enabled && !SinkSideActive,
        // which fakes a block, moves the handle through NotReady to the tail of Ready, and flips
        // the two cores' serial execution order depending on host thread scheduling.
        public static void Unhalt(IMachine machine, ICPU cpu)
        {
            cpu.IsHalted = false;
            var baseCpu = cpu as BaseCPU;
            if(baseCpu == null || baseCpu.TimeHandle == null)
            {
                return;
            }
            var wait = new SpinWait();
            while(!baseCpu.TimeHandle.SinkSideActive && !baseCpu.TimeHandle.DetachRequested
                && !baseCpu.IsPaused && !baseCpu.IsHalted && !machine.IsPaused)
            {
                wait.SpinOnce();
            }
        }

        // The first core runs again after a reset that ended a deep sleep.
        public void Release()
        {
            if(bDeep)
            {
                bDeep = false;
                Unhalt(machine, machine.SystemBus.GetCPUs().OfType<BaseCPU>().First());
            }
        }

        // The timer's target, or none.
        public void SetAlarm(ulong? ticks)
        {
            ring.Enabled = false;
            alarm = ticks;
            bRang = false;
            if(!ticks.HasValue)
            {
                return;
            }
            var us = Math.Max(1.0, Math.Ceiling((ticks.Value - (double)Ticks) * 1e6 / SlowHz));
            ring.Limit = (ulong)us;
            ring.ResetValue();
            ring.Enabled = true;
        }

        public void Request(uint wakeEnable, uint rejectEnable, bool deep)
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
            if(!((enabled & timerBit) != 0 && alarm.HasValue && !bRang) && !((enabled & pinBit) != 0 && pins.HasWakePin)
                && !((enabled & parts.ExtBit) != 0 && owner.Peek(parts.ExtSelect) != 0))
            {
                owner.Log(LogLevel.Error, "WRONG, nothing will wake it");
            }
            bAsleep = true;
            bDeep = deep;
            owner.Log(LogLevel.Info, "{0} at {1} us", deep ? "off" : "stopped", NowUs());
            foreach(var model in still)
            {
                model.Freeze();
            }
            halted = machine.SystemBus.GetCPUs().OfType<BaseCPU>().Where(cpu => !cpu.IsHalted).ToList();
            foreach(var cpu in halted)
            {
                cpu.IsHalted = true;
            }
            if(deep)
            {
                LoseRam();
                Press();
            }
            Look();
        }

        private void LoseRam()
        {
            var noise = new Random((int)++offs);
            for(var i = 0; i < parts.Ram.Length; i += 2)
            {
                var bytes = new byte[parts.Ram[i + 1]];
                noise.NextBytes(bytes);
                machine.SystemBus.WriteBytes(bytes, parts.Ram[i]);
            }
        }

        private void Press()
        {
            var mine = offs;
            var select = owner.Peek(parts.ExtSelect);
            if(PressUs == 0 || select == 0)
            {
                return;
            }
            machine.ScheduleAction(TimeInterval.FromMicroseconds(PressUs), _ =>
            {
                if(bAsleep && mine == offs)
                {
                    var pin = Enumerable.Range(0, 32).First(p => (select >> p & 1) != 0);
                    pins.SetPin(pin, true);
                    pins.SetPin(pin, false);
                }
            });
        }

        // The selected pins that have their level.
        private uint ExtActive()
        {
            var select = owner.Peek(parts.ExtSelect);
            var high = owner.Peek(parts.ExtLevel);
            if(parts.IsOneLevel)
            {
                high = (high >> 31) != 0 ? ~0U : 0;
            }
            var active = 0U;
            for(var p = 0; p < 32; p++)
            {
                if((select >> p & 1) != 0 && pins.GetPin(p) == ((high >> p & 1) != 0))
                {
                    active |= 1U << p;
                }
            }
            return active;
        }

        private uint Active()
        {
            return enabled & ((bRang ? timerBit : 0U) | (pins.IsWakePinActive ? pinBit : 0U) | (ExtActive() != 0 ? parts.ExtBit : 0U));
        }

        private void Look()
        {
            if(!bAsleep || Active() == 0)
            {
                return;
            }
            bAsleep = false;
            var cause = Active();
            if((cause & parts.ExtBit) != 0)
            {
                owner.SetWokenPins(ExtActive());
            }
            machine.ScheduleAction(TimeInterval.FromMicroseconds(Math.Max(1U, WakeUs)), _ =>
            {
                onWake(cause);
                foreach(var model in still)
                {
                    model.Thaw();
                }
                if(bDeep)
                {
                    owner.Log(LogLevel.Info, "on at {0} us", NowUs());
                    owner.EndDeepSleep();
                    return;
                }
                owner.Log(LogLevel.Info, "woke at {0} us", NowUs());
                foreach(var cpu in halted)
                {
                    Unhalt(machine, cpu);
                }
            });
        }

        private ulong NowUs() => (ulong)machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds;

        private readonly IMachine machine;
        private readonly IEmbrEspSleeper owner;
        private readonly EmbrEspSleepParts parts;
        private readonly uint timerBit, pinBit;
        private readonly Action<uint> onWake, onReject;
        private IEmbrEspWakePins pins;
        private List<IEmbrEspStandsStill> still;
        private List<BaseCPU> halted = new List<BaseCPU>();
        private ulong? alarm;
        private bool bRang, bAsleep, bDeep;
        private uint enabled, offs;
        private readonly LimitTimer ring;
    }
}
