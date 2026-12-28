//
// Embr STM32F411 and STM32G474 twins: PWR, and what Stop mode does to the clocks (RM0383
// 5.3.4, RM0440 6.3).
//
// Wire the core's deep sleep to input 0:  nvic: InDeepSleep -> pwr@0
//
// In Stop mode the HSE and the PLL are off, and the chip comes back on the HSI. Renode's
// timers can't stand still, so one that the firmware leaves on, with an interrupt, is an error in the log: here
// it would wake the core, and on a chip it wouldn't. So is a chip that is still on the HSI
// 5 ms after it woke, although it wasn't before. The log has every sleep's start and end.
//
// In Standby the RAM is overwritten with noise and the core halts, until the RTC (input 1), a
// wake-up pin (inputs from 2) or any other reset starts the program anew.
//
using System;
using System.Collections.Generic;
using System.Linq;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.CPU;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrStm32Pwr : IDoubleWordPeripheral, IGPIOReceiver, IKnownSize
    {
        public EmbrStm32Pwr(IMachine machine, bool g4 = false)
        {
            this.g4 = g4;
            timers = g4 ? G4Timers : F4Timers;
            this.machine = machine;
            Reset();
        }

        public long Size => 0x400;

        public void Reset()
        {
            Array.Clear(regs, 0, regs.Length);
            regs[0] = g4 ? 0x200U : 0x8000U;
            regs[8 / 4] = g4 ? 0x8000U : 0;
            regs[0x80 / 4] = g4 ? 0x100U : 0;
            stopped = false;
            if(off || !g4)
            {
                wokenBy = g4 ? waking & ~ByTime : waking; // The F4's flag doesn't outlive another reset; the G4's do
            }
            waking = 0;
            off = false;
            ++offs;
        }

        // How long after the chip was turned off somebody presses wake-up pin 1; 0: nobody.
        public uint PressUs { get; set; }

        // F4: CSR with VOSRDY. G4: SR1; nothing in SR2, whose VOSF is a wait.
        public uint ReadDoubleWord(long offset)
        {
            if(!g4 && offset == 4)
            {
                return 0x4000U | (regs[1] & Ewup) | (standby ? 2U : 0) | (wokenBy != 0 ? 1U : 0);
            }
            if(g4 && offset == 0x10)
            {
                return wokenBy | (standby ? 0x100U : 0) | (rtc ? 0x8000U : 0);
            }
            return regs[offset / 4];
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            if(!g4 && offset == 0)
            {
                Forget((value & 4) != 0 ? ~0U : 0, (value & 8) != 0);
                value &= ~0xCU; // CWUF and CSBF read as 0
            }
            if(g4 && offset == 0x18)
            {
                Forget(value & 0x1F, (value & 0x100) != 0);
            }
            if(!g4 && offset == 4)
            {
                regs[1] = value & Ewup;
                SeePins(0);
                return;
            }
            if(g4 && (offset == 0x10 || offset == 0x14 || offset == 0x18))
            {
                return;
            }
            regs[offset / 4] = value;
            if(g4 && (offset == 8 || offset == 0xC))
            {
                SeePins(0); // An active level counts when its pin is enabled, too
            }
        }

        // 0: the core's deep sleep. 1: the RTC. From 2: the wake-up pins from 1.
        public void OnGPIO(int number, bool asleep)
        {
            if(number == 1)
            {
                rtc = asleep;
                if(asleep)
                {
                    WakeBy(ByTime);
                }
                return;
            }
            if(number > 1)
            {
                var before = Active;
                levels = asleep ? levels | 1U << number - 2 : levels & ~(1U << number - 2);
                SeePins(before);
                return;
            }
            if(asleep == stopped)
            {
                return;
            }
            stopped = asleep;
            var now = (ulong)machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds;
            this.Log(LogLevel.Info, "{0} at {1} us", asleep ? "stopped" : "woke", now);
            var bus = machine.SystemBus;
            if(!asleep)
            {
                var mine = ++wakes;
                if(wasOn != 0)
                {
                    machine.ScheduleAction(TimeInterval.FromMilliseconds(5), _ =>
                    {
                        if(mine == wakes && !stopped && (bus.ReadDoubleWord(rcc + 8) & 0xC) != wasOn)
                        {
                            this.Log(LogLevel.Error, "WRONG, still on the HSI 5 ms after it woke");
                        }
                    });
                }
                return;
            }
            if(g4 ? (regs[0] & 7) > 1 : (regs[0] & 2) != 0)
            {
                TurnOff(bus);
                return;
            }
            foreach(var timer in timers)
            {
                if((bus.ReadDoubleWord(timer.Value) & 1) != 0 && bus.ReadDoubleWord(timer.Value + 0xC) != 0)
                {
                    this.Log(LogLevel.Error, "WRONG, {0} still counts", timer.Key);
                }
            }
            // The core sleeps: nobody sees this before it wakes.
            var config = bus.ReadDoubleWord(rcc + 8);
            if(wasOn != 0 && (config & 0xC) != wasOn)
            {
                this.Log(LogLevel.Error, "WRONG, asleep again without its clocks back");
            }
            if((config & 0xC) != HsiSelected << 2)
            {
                wasOn = config & 0xC;
            }
            bus.WriteDoubleWord(rcc, (bus.ReadDoubleWord(rcc) & ~(HseOn | PllOn)) | (g4 ? 0x100U : 1U));
            bus.WriteDoubleWord(rcc + 8, (config & ~3U) | HsiSelected);
        }

        // Standby: the core, the RAM and all registers lose their power. What is left is here,
        // in the RTC, the backup registers and the watchdog.
        private void TurnOff(IBusController bus)
        {
            if(g4 && (regs[0] & 7) != 3)
            {
                this.Log(LogLevel.Error, "WRONG, Shutdown isn't modelled");
            }
            if(wokenBy != 0 || rtc)
            {
                this.Log(LogLevel.Error, "WRONG, off with a wake-up on record");
            }
            off = standby = true;
            wasOn = 0;
            this.Log(LogLevel.Info, "off at {0} us", (ulong)machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds);
            foreach(var cpu in bus.GetCPUs().OfType<BaseCPU>())
            {
                cpu.IsHalted = true;
            }
            var noise = new byte[RamBytes];
            new Random((int)++offs).NextBytes(noise);
            bus.WriteBytes(noise, Ram);
            var mine = offs;
            if(PressUs != 0)
            {
                machine.ScheduleAction(TimeInterval.FromMicroseconds(PressUs), _ =>
                {
                    if(off && mine == offs)
                    {
                        // One that wants the low level sees that, as nothing holds the pin.
                        this.Log(LogLevel.Info, "wake-up pin 1");
                        if((Enabled & 1) != 0)
                        {
                            WakeBy(1);
                        }
                    }
                });
            }
        }

        private void SeePins(uint before)
        {
            var now = Active & ~before;
            if(now != 0)
            {
                WakeBy(now);
            }
        }

        private void WakeBy(uint reason)
        {
            if(!off)
            {
                wokenBy |= g4 ? reason & ~ByTime : reason;
                return;
            }
            if(waking != 0 || g4 && reason == ByTime && (regs[8 / 4] & 0x8000) == 0)
            {
                return;
            }
            waking = reason;
            this.Log(LogLevel.Info, "on at {0} us", (ulong)machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds);
            machine.SystemBus.WriteDoubleWord(NextCause, 0x08000000); // Counts as a power reset
            machine.RequestReset();
        }

        private void Forget(uint reasons, bool flag)
        {
            wokenBy &= ~reasons;
            standby &= !flag;
        }

        private uint Enabled => g4 ? regs[8 / 4] & 0x1F : (regs[1] & Ewup) >> 8;
        private uint Active => Enabled & (g4 ? levels ^ (regs[0xC / 4] & 0x1F) : levels);

        private const uint Ewup = 1U << 8, ByTime = 1U << 31;
        private const ulong Ram = 0x20000000, NextCause = 0x60000004;
        private const int RamBytes = 0x20000;

        private static readonly Dictionary<string, ulong> G4Timers = new Dictionary<string, ulong>
        {
            { "TIM1", 0x40012C00 }, { "TIM2", 0x40000000 }, { "TIM3", 0x40000400 }, { "TIM4", 0x40000800 },
            { "TIM5", 0x40000C00 }, { "TIM6", 0x40001000 }, { "TIM7", 0x40001400 }, { "TIM8", 0x40013400 },
            { "TIM15", 0x40014000 }, { "TIM16", 0x40014400 }, { "TIM17", 0x40014800 },
        };
        private static readonly Dictionary<string, ulong> F4Timers = new Dictionary<string, ulong>
        {
            { "TIM1", 0x40010000 }, { "TIM2", 0x40000000 }, { "TIM3", 0x40000400 }, { "TIM4", 0x40000800 },
            { "TIM5", 0x40000C00 }, { "TIM9", 0x40014000 }, { "TIM10", 0x40014400 }, { "TIM11", 0x40014800 },
        };
        private ulong rcc => g4 ? 0x40021000UL : 0x40023800UL;
        private uint HsiSelected => g4 ? 1U : 0;
        private const uint HseOn = 1U << 16, PllOn = 1U << 24;

        private readonly IMachine machine;
        private readonly bool g4;
        private readonly Dictionary<string, ulong> timers;
        private readonly uint[] regs = new uint[0x100];
        private uint wasOn, wakes;
        private uint levels, wokenBy, waking, offs;
        private bool stopped, off, standby, rtc;
    }
}
