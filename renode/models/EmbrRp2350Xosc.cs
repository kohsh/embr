//
// Embr RP2350 twin: the crystal oscillator, and the DORMANT state, which stops everything on
// the chip but the always-on timer (RP2350 datasheet, 6.5.3 and 8.2).
//
// Writing the keyword to DORMANT halts the cores and freezes TIMER0, TIMER1 and the watchdog. An alarm of
// the always-on timer or a pin (IO_BANK0's DORMANT_WAKE) ends it, after the crystal's
// start-up time. The datasheet's warnings are errors in Renode's log: the chip still running
// from a PLL, a PLL that hasn't been stopped, or nothing that could wake it.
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
    public class EmbrRp2350Xosc : IDoubleWordPeripheral, IKnownSize
    {
        public EmbrRp2350Xosc(IMachine machine, EmbrRp2350Timer timer0, EmbrRp2350Timer timer1,
            EmbrRp2350Watchdog watchdog, EmbrRp2350AonTimer aonTimer, EmbrRp2350IoBank0 pins)
        {
            this.machine = machine;
            timers = new[] { timer0, timer1 };
            this.watchdog = watchdog;
            this.aonTimer = aonTimer;
            this.pins = pins;
            aonTimer.AlarmRose += Wake;
            pins.DormantWake += Wake;
            Reset();
        }

        public long Size => 0x4000;

        // How much longer than the program has set the crystal takes.
        public uint LateUs { get; set; }

        public void Reset()
        {
            Array.Clear(regs, 0, regs.Length);
            regs[0] = 0xAA0;
            regs[Startup / 4] = 0xC4;
            asleep = waking = false;
        }

        public uint ReadDoubleWord(long offset)
        {
            var reg = offset & 0xFFF;
            // STATUS: enabled, and stable unless it has yet to start again.
            return reg == Status ? 0x1000U | (asleep ? 0 : 1U << 31) : regs[reg / 4];
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            var now = Rp2350BusAlias.ApplyWrite(regs[(offset & 0xFFF) / 4], offset, value, out var reg);
            if(reg == Dormant)
            {
                if(now == Coma)
                {
                    Sleep();
                }
                return;
            }
            regs[reg / 4] = now;
        }

        private void Sleep()
        {
            var bus = machine.SystemBus;
            if((bus.ReadDoubleWord(Clocks + 0x3C) & 1) != 0)
            {
                this.Log(LogLevel.Error, "WRONG, dormant while the system runs from a PLL");
            }
            foreach(var pll in new[] { PllSys, PllUsb })
            {
                if((bus.ReadDoubleWord(pll + 4) & 1) == 0)
                {
                    this.Log(LogLevel.Error, "WRONG, dormant with a PLL on");
                }
            }
            if(!aonTimer.CanWake && !pins.CanWake)
            {
                this.Log(LogLevel.Error, "WRONG, nothing will wake it");
            }
            asleep = true;
            waking = false;
            this.Log(LogLevel.Info, "stopped at {0} us", NowUs());
            foreach(var timer in timers)
            {
                timer.Freeze();
            }
            watchdog.Freeze();
            halted = bus.GetCPUs().OfType<BaseCPU>().Where(cpu => !cpu.IsHalted).ToList();
            foreach(var cpu in halted)
            {
                cpu.IsHalted = true;
            }
            if(aonTimer.IsRinging || pins.IsWaking)
            {
                Wake();
            }
        }

        private void Wake()
        {
            if(!asleep || waking)
            {
                return;
            }
            waking = true;
            var startUs = (regs[Startup / 4] & 0x3FFF) * 256UL / 12 + LateUs;
            machine.ScheduleAction(TimeInterval.FromMicroseconds(startUs), _ =>
            {
                asleep = waking = false;
                foreach(var timer in timers)
                {
                    timer.Thaw();
                }
                watchdog.Thaw();
                this.Log(LogLevel.Info, "woke at {0} us", NowUs());
                foreach(var cpu in halted)
                {
                    cpu.IsHalted = false;
                }
                machine.ScheduleAction(TimeInterval.FromMicroseconds(RestartUs), __ => CheckClocks());
            });
        }

        // A program that has set up the system's PLL runs from it, and has to again.
        private void CheckClocks()
        {
            var bus = machine.SystemBus;
            if(asleep || bus.ReadDoubleWord(PllSys + 8) == 0)
            {
                return;
            }
            if((bus.ReadDoubleWord(PllSys + 4) & 0x29) != 0 || (bus.ReadDoubleWord(Clocks + 0x3C) & 1) == 0)
            {
                this.Log(LogLevel.Error, "WRONG, the system doesn't run from its PLL again");
            }
            if((bus.ReadDoubleWord(Clocks + 0x48) & (1U << 11)) == 0)
            {
                this.Log(LogLevel.Error, "WRONG, the peripherals' clock hasn't come back");
            }
        }

        private ulong NowUs() => (ulong)machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds;

        private const long Status = 0x04, Dormant = 0x08, Startup = 0x0C;
        private const ulong RestartUs = 400; // For the PLLs, at the most
        private const uint Coma = 0x636F6D61;
        private const ulong Clocks = 0x40010000, PllSys = 0x40050000, PllUsb = 0x40058000;

        private readonly IMachine machine;
        private readonly EmbrRp2350Timer[] timers;
        private readonly EmbrRp2350Watchdog watchdog;
        private readonly EmbrRp2350AonTimer aonTimer;
        private readonly EmbrRp2350IoBank0 pins;
        private readonly uint[] regs = new uint[0x400];
        private List<BaseCPU> halted = new List<BaseCPU>();
        private bool asleep, waking;
    }
}
