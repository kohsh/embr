//
// Embr STM32F411 twin: PWR, and what Stop mode does to the clocks (RM0383 5.3.4).
//
// Wire the core's deep sleep to input 0:  nvic: InDeepSleep -> pwr@0
//
// In Stop mode the HSE and the PLL are off, and the chip comes back on the HSI. Renode's
// timers can't stand still, so one that the firmware leaves on, with an interrupt, is an error in the log: here
// it would wake the core, and on a chip it wouldn't. So is a chip that is still on the HSI
// 5 ms after it woke, although it wasn't before. The log has every sleep's start and end.
//
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrStm32F4Pwr : IDoubleWordPeripheral, IGPIOReceiver, IKnownSize
    {
        public EmbrStm32F4Pwr(IMachine machine)
        {
            this.machine = machine;
            Reset();
        }

        public long Size => 0x400;

        public void Reset()
        {
            cr = 0x8000;
            stopped = false;
        }

        // CSR: VOSRDY.
        public uint ReadDoubleWord(long offset) => offset == 0 ? cr : offset == 4 ? 0x4000U : 0;

        public void WriteDoubleWord(long offset, uint value)
        {
            if(offset == 0)
            {
                cr = value & ~0xCU; // CWUF and CSBF read as 0
            }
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
                        if(mine == wakes && !stopped && (bus.ReadDoubleWord(Rcc + 8) & 0xC) != wasOn)
                        {
                            this.Log(LogLevel.Error, "WRONG, still on the HSI 5 ms after it woke");
                        }
                    });
                }
                return;
            }
            if((cr & 2) != 0)
            {
                this.Log(LogLevel.Error, "WRONG, Standby isn't modelled");
            }
            foreach(var timer in Timers)
            {
                if((bus.ReadDoubleWord(timer.Value) & 1) != 0 && bus.ReadDoubleWord(timer.Value + 0xC) != 0)
                {
                    this.Log(LogLevel.Error, "WRONG, {0} still counts", timer.Key);
                }
            }
            // The core sleeps: nobody sees this before it wakes.
            var config = bus.ReadDoubleWord(Rcc + 8);
            if(wasOn != 0 && (config & 0xC) == 0)
            {
                this.Log(LogLevel.Error, "WRONG, asleep again without its clocks back");
            }
            wasOn |= config & 0xC;
            bus.WriteDoubleWord(Rcc, (bus.ReadDoubleWord(Rcc) & ~(HseOn | PllOn)) | 1);
            bus.WriteDoubleWord(Rcc + 8, config & ~3U);
        }

        private static readonly Dictionary<string, ulong> Timers = new Dictionary<string, ulong>
        {
            { "TIM1", 0x40010000 }, { "TIM2", 0x40000000 }, { "TIM3", 0x40000400 }, { "TIM4", 0x40000800 },
            { "TIM5", 0x40000C00 }, { "TIM9", 0x40014000 }, { "TIM10", 0x40014400 }, { "TIM11", 0x40014800 },
        };
        private const ulong Rcc = 0x40023800;
        private const uint HseOn = 1U << 16, PllOn = 1U << 24;

        private readonly IMachine machine;
        private uint cr, wasOn, wakes;
        private bool stopped;
    }
}
