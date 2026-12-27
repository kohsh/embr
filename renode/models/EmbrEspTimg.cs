//
// Embr ESP32-P4 twin: ESP32 timer group (TIMG0/TIMG1).
//
//  - RTC slow-clock calibration: START reports RDY with CALI_VALUE = the
//    XTAL cycles that RTC_CALI_MAX slow-clock cycles take.
//  - MWDT: the main system watchdog (EmbrEspWdt): key-protected, four stages
//    (OFF / INT / RESET_CPU / RESET_SYSTEM), XTAL / CLK_PRESCALE ticks,
//    configuration latched by WDT_CONF_UPDATE_EN; an INT stage raises the
//    WDT interrupt (IRQ, INT_RAW/ST bit 2), a reset stage resets the system
//    through the LP domain with reason MWDT.
//  - The general-purpose timers T0 and T1 (EmbrEspTimgCounter), with an interrupt each.
//
using Antmicro.Renode.Core;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrEspTimg : EmbrEspRegs, IEmbrEspStandsStill
    {
        public EmbrEspTimg(IMachine machine, IEmbrEspResetController resetController = null,
                           uint xtalHz = 40000000, uint slowHz = 136000,
                           uint apbHz = 0) : base(machine, 0x1000)
        {
            this.xtalHz = xtalHz;
            SlowHz = slowHz;
            this.resetController = resetController;
            IRQ = new GPIO();
            Timer0 = new GPIO();
            Timer1 = new GPIO();
            counters = new EmbrEspTimgCounter[2];
            for(var i = 0; i < counters.Length; i++)
            {
                var bit = 1U << i;
                counters[i] = new EmbrEspTimgCounter(machine, xtalHz, apbHz, () =>
                {
                    Poke(IntRaw, Peek(IntRaw) | bit);
                    UpdateIrq();
                });
            }
            ForceBits(RtcCaliCfg, CaliRdy);
            wdt = new EmbrEspWdt(machine, "mwdt", WdtAction, level =>
            {
                Poke(IntRaw, Peek(IntRaw) | WdtInt);
                UpdateIrq();
            });
        }

        public GPIO IRQ { get; }
        public GPIO Timer0 { get; }
        public GPIO Timer1 { get; }

        // What the slow clock really runs at: the calibration finds out.
        public uint SlowHz { get; set; }

        public void Freeze()
        {
            foreach(var counter in counters)
            {
                counter.Freeze();
            }
            wdt.Freeze();
        }

        public void Thaw()
        {
            foreach(var counter in counters)
            {
                counter.Thaw();
            }
            wdt.Thaw();
        }

        public override void Reset()
        {
            base.Reset();
            wdt.Stop();
            wdt.Unlocked = false;
            foreach(var counter in counters)
            {
                counter.Reset();
            }
            UpdateIrq();
        }

        public override uint ReadDoubleWord(long offset)
        {
            return IsCounter(offset) ? counters[offset / EmbrEspTimgCounter.Size].Read(offset % EmbrEspTimgCounter.Size)
                                     : base.ReadDoubleWord(offset);
        }

        public override void WriteDoubleWord(long offset, uint value)
        {
            if(IsCounter(offset))
            {
                counters[offset / EmbrEspTimgCounter.Size].Write(offset % EmbrEspTimgCounter.Size, value);
                return;
            }
            if(offset >= WdtConfig0 && offset <= WdtFeed && !wdt.Unlocked)
            {
                return;   // write-protected
            }
            base.WriteDoubleWord(offset, value);
        }

        protected override void OnWrite(long offset, uint value)
        {
            switch(offset)
            {
            case RtcCaliCfg:
                if((value & CaliStart) != 0)
                {
                    var max = (value >> 16) & 0x7FFF;
                    var cycles = (ulong)max * xtalHz / SlowHz;
                    Poke(RtcCaliCfg1, (uint)((cycles & 0x1FFFFFF) << 7));
                }
                return;
            case WdtWprotect:
                wdt.Unlocked = value == EmbrEspWdt.Key;
                return;
            case WdtConfig0:
                if((value & ConfUpdate) != 0)
                {
                    Poke(WdtConfig0, value & ~ConfUpdate);
                    ConfigureWdt();
                }
                return;
            case WdtFeed:
                wdt.Feed();
                return;
            case IntEna:
                UpdateIrq();
                return;
            case IntClr:
                Poke(IntRaw, Peek(IntRaw) & ~value);
                Poke(IntClr, 0);
                UpdateIrq();
                return;
            }
        }

        private void ConfigureWdt()
        {
            var cfg = Peek(WdtConfig0);
            var actions = new int[4];
            var holds = new uint[4];
            for(var s = 0; s < 4; s++)
            {
                actions[s] = (int)((cfg >> (29 - 2 * s)) & 0x3);
                holds[s] = Peek(WdtConfig2 + 4 * s);
            }
            var prescale = (Peek(WdtConfig1) >> 16) & 0xFFFF;
            if(prescale == 0)
            {
                prescale = 1;
            }
            wdt.Configure((cfg & WdtEn) != 0, actions, holds, (double)prescale / xtalHz);
        }

        private void WdtAction(int action)
        {
            if(resetController == null)
            {
                return;
            }
            if(action == 2)
            {
                resetController.SystemReset(EmbrEspResetReason.CpuMwdt, "MWDT CPU reset");
            }
            else
            {
                resetController.SystemReset(EmbrEspResetReason.CoreMwdt, "MWDT system reset");
            }
        }

        private void UpdateIrq()
        {
            var st = Peek(IntRaw) & Peek(IntEna);
            Poke(IntSt, st);
            IRQ.Set((st & WdtInt) != 0);
            Timer0.Set((st & 1U) != 0);
            Timer1.Set((st & 2U) != 0);
        }

        private bool IsCounter(long offset) => offset < counters.Length * EmbrEspTimgCounter.Size;

        private const long WdtConfig0 = 0x48, WdtConfig1 = 0x4C, WdtConfig2 = 0x50;
        private const long WdtFeed = 0x60, WdtWprotect = 0x64;
        private const long RtcCaliCfg = 0x68;
        private const long RtcCaliCfg1 = 0x6C;
        private const long IntEna = 0x70, IntRaw = 0x74, IntSt = 0x78, IntClr = 0x7C;
        private const uint CaliRdy = 1U << 15;
        private const uint CaliStart = 1U << 31;
        private const uint WdtEn = 1U << 31, ConfUpdate = 1U << 22, WdtInt = 1U << 2;

        private readonly uint xtalHz;
        private readonly IEmbrEspResetController resetController;
        private readonly EmbrEspWdt wdt;
        private readonly EmbrEspTimgCounter[] counters;
    }
}
