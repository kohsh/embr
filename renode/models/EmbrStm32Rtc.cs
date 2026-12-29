//
// Embr STM32F411 and STM32G474 twins: the RTC as far as a sleep uses it (RM0383 17, RM0440 37): the calendar's time and
// sub-seconds, and the wake-up timer, on an LSI whose real rate the test picks (17 to 47 kHz
// on real chips, DS10314 table 40).
//
// It is strict where a chip is silent: a write without the key, without PWR's DBP, to the
// prescalers outside of the initialisation, or to a wake-up timer that is on, is an error in
// Renode's log and changes nothing.
//
// The G4 has some registers elsewhere: Map() turns them into the F4's.
//
// WakeupIRQ is the wake-up timer, for EXTI line 22 on the F4 and 20 on the G4.
//
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Timers;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrStm32Rtc : IDoubleWordPeripheral, IKnownSize
    {
        public EmbrStm32Rtc(IMachine machine, uint lsiHz = 32000, bool g4 = false)
        {
            this.g4 = g4;
            this.machine = machine;
            LsiHz = lsiHz;
            WakeupIRQ = new GPIO();
            // One timer, on while the wake-up timer is: a ScheduleAction at each start stayed in
            // Renode's clock until its time, over 1,300 at once in sleep_off_sweep.
            wakeDue = new LimitTimer(machine.ClockSource, 1000000, this, "rtc-wakeup", 1,
                Direction.Descending, enabled: false, workMode: WorkMode.Periodic, eventEnabled: true,
                autoUpdate: true);
            wakeDue.LimitReached += WakeUp;
            Reset();
        }

        public GPIO WakeupIRQ { get; }

        // How many entries Renode's clock holds: a check that they don't add up.
        public int ClockEntries => System.Linq.Enumerable.Count(machine.ClockSource.GetAllClockEntries());
        public long Size => 0x400;

        // What the LSI really runs at. Set it before the start.
        public uint LsiHz { get; set; }

        // How much later than it should the wake-up timer goes off, from its fourth start on:
        // a chip whose crystal takes long is as late, and passes what was due meanwhile.
        public uint LateUs { get; set; }

        public void Reset()
        {
            // A system reset leaves the backup domain alone, so the time goes on, and the
            // wake-up timer with its line, too.
            unlocked = 0;
        }

        public uint ReadDoubleWord(long offset)
        {
            var ticks = Ticks;
            if(g4 && offset == G4Status)
            {
                return wutf ? 1U << 2 : 0;
            }
            if(!g4 && offset >= Backup && offset < Backup + 4 * backup.Length)
            {
                return backup[(offset - Backup) / 4];
            }
            switch(Map(offset))
            {
            case TR:
                var second = (uint)(ticks / Second % 86400);
                return Bcd(second / 3600) << 16 | Bcd(second / 60 % 60) << 8 | Bcd(second % 60);
            case SSR: return (uint)(Second - 1 - ticks % Second);
            case CR: return cr;
            case PRER: return prer;
            case WUTR: return wutr;
            case ISR:
                return (init ? 0xC0U : 0U) | (wutf ? Wutf : 0U)
                       | ((cr & Wute) == 0 && ticks >= writableAt ? Wutwf : 0U) | 0x20U;
            default: return 0;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            if(g4 && offset == G4Clear)
            {
                // A 1 clears, and needs no key; the F4 wants a 0 in ISR.
                offset = ISR;
                value = (value & (1U << 2)) != 0 ? ~(Wutf | 0x80U) : ~0x80U;
            }
            else
            {
                offset = Map(offset);
                if(g4 && offset == ISR)
                {
                    value |= Wutf; // ICSR hasn't got the flag
                }
            }
            if((machine.SystemBus.ReadDoubleWord(PwrCr) & 0x100) == 0)
            {
                this.Log(LogLevel.Error, "WRONG, a write to 0x{0:X} without PWR's DBP", offset);
                return;
            }
            if(!g4 && offset >= Backup && offset < Backup + 4 * backup.Length)
            {
                backup[(offset - Backup) / 4] = value; // Needs no key
                return;
            }
            if(offset == WPR)
            {
                unlocked = value == 0xCA ? 1 : value == 0x53 && unlocked == 1 ? 2 : 0;
                return;
            }
            if(offset == ISR && (value & Wutf) == 0)
            {
                wutf = false; // Needs no key
                WakeupIRQ.Unset();
            }
            if(unlocked != 2)
            {
                if(offset != ISR)
                {
                    this.Log(LogLevel.Error, "WRONG, a write to 0x{0:X} without the key", offset);
                }
                return;
            }
            switch(offset)
            {
            case ISR: init = (value & 0x80) != 0; break;
            case PRER:
                if(!init)
                {
                    this.Log(LogLevel.Error, "WRONG, prescalers written while it runs");
                    return;
                }
                prer = value;
                break;
            case WUTR:
                if((cr & Wute) != 0 || Ticks < writableAt)
                {
                    this.Log(LogLevel.Error, "WRONG, WUTR written before WUTWF");
                    return;
                }
                wutr = value & 0xFFFF;
                break;
            case CR: WriteControl(value); break;
            }
        }

        private void WriteControl(uint value)
        {
            var was = cr;
            if(((was ^ value) & 7) != 0 && ((was & Wute) != 0 || Ticks < writableAt))
            {
                this.Log(LogLevel.Error, "WRONG, WUCKSEL changed before WUTWF");
            }
            cr = value;
            if((was & Wute) != 0 && (value & Wute) == 0)
            {
                writableAt = Ticks + 2;
                wakeDue.Enabled = false;
            }
            if((was & Wute) == 0 && (value & Wute) != 0)
            {
                ++starts;
                Start();
            }
        }

        // Every period from now on, until the wake-up timer is off. Its period can't change
        // meanwhile: WUTR and WUCKSEL are written only while it is off.
        private void Start()
        {
            var divider = (cr & 7) < 4 ? 16U >> (int)(cr & 3) : (uint)Second;
            var us = (ulong)Math.Ceiling((wutr + 1.0) * divider * 1e6 / LsiHz) + (starts > 3 ? LateUs : 0);
            wakeDue.Enabled = false;
            wakeDue.Limit = Math.Max(1UL, us);
            wakeDue.ResetValue();
            wakeDue.Enabled = true;
        }

        private void WakeUp()
        {
            wutf = true;
            WakeupIRQ.Set((cr & Wutie) != 0);
        }

        private ulong Ticks =>
            (ulong)(machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds * (double)LsiHz / 1e6);

        private static uint Bcd(uint value) => value / 10 << 4 | value % 10;

        // The G4's SSR, ICSR, CR and WUTR as the F4's.
        private long Map(long offset)
        {
            if(!g4)
            {
                return offset;
            }
            switch(offset)
            {
            case 0x08: return SSR;
            case 0x18: return CR;
            case SSR: return -1;
            default: return offset;
            }
        }

        private const long G4Status = 0x50, G4Clear = 0x5C;
        private const long TR = 0x00, CR = 0x08, ISR = 0x0C, PRER = 0x10, WUTR = 0x14, WPR = 0x24, SSR = 0x28;
        private const uint Wute = 1U << 10, Wutie = 1U << 14, Wutf = 1U << 10, Wutwf = 1U << 2;
        private const ulong Second = 32768; // What Embr sets the prescalers to
        private const ulong PwrCr = 0x40007000;

        private readonly IMachine machine;
        private readonly bool g4;
        private readonly LimitTimer wakeDue;
        private uint cr, wutr = 0xFFFF, prer = 0x7F00FF, starts;
        private ulong writableAt;
        private readonly uint[] backup = new uint[20]; // The F4's; a reset leaves them alone
        private const long Backup = 0x50;
        private int unlocked;
        private bool init, wutf;
    }

    // The G4's backup registers, which are TAMP's.
    public class EmbrStm32Tamp : IDoubleWordPeripheral, IKnownSize
    {
        public EmbrStm32Tamp(IMachine machine)
        {
            this.machine = machine;
        }

        public long Size => 0x400;

        public void Reset()
        {
            // Only the loss of power clears them
        }

        public uint ReadDoubleWord(long offset) => Has(offset) ? backup[(offset - Backup) / 4] : 0;

        public void WriteDoubleWord(long offset, uint value)
        {
            if((machine.SystemBus.ReadDoubleWord(0x40007000) & 0x100) == 0)
            {
                this.Log(LogLevel.Error, "WRONG, a write to 0x{0:X} without PWR's DBP", offset);
            }
            else if(Has(offset))
            {
                backup[(offset - Backup) / 4] = value;
            }
        }

        private bool Has(long offset) => offset >= Backup && offset < Backup + 4 * backup.Length;

        private const long Backup = 0x100;
        private readonly IMachine machine;
        private readonly uint[] backup = new uint[32];
    }
}
