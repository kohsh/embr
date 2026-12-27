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
using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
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
            regs[0x80 / 4] = g4 ? 0x100U : 0;
            stopped = false;
        }

        // F4: CSR's VOSRDY. G4: nothing in SR1 and SR2, whose VOSF is a wait.
        public uint ReadDoubleWord(long offset) => !g4 && offset == 4 ? 0x4000U : regs[offset / 4];

        public void WriteDoubleWord(long offset, uint value)
        {
            if(!g4 && offset == 0)
            {
                value &= ~0xCU; // CWUF and CSBF read as 0
            }
            if(!g4 && offset == 4 || g4 && (offset == 0x10 || offset == 0x14 || offset == 0x18))
            {
                return;
            }
            regs[offset / 4] = value;
        }

        public void OnGPIO(int number, bool asleep)
        {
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
                this.Log(LogLevel.Error, "WRONG, Standby isn't modelled");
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
        private bool stopped;
    }
}
