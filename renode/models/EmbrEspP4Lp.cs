//
// Embr ESP32-P4 twin: the LP always-on domain (LP_SYS, LP_CLKRST, PMU, LP_WDT,
// eFuse ... at 0x50110000, 0x20000) and the watchdog engine the timer groups
// share.
//
//  - EmbrEspWdt: a four-stage watchdog (OFF / INT / RESET_CPU /
//    RESET_SYSTEM / RESET_RTC per stage) on virtual time, write-protected by
//    the 0x50D83AA1 key, fed by FEED.
//  - EmbrEspP4Lp: storage that survives system resets (the LP domain only
//    resets on a chip reset), a dynamic LP_CLKRST_RESET_CAUSE, HP core
//    software reset (LP_CLKRST_HPCPU_RESET_CTRL0), PMU core stall with
//    HP_SYSTEM_CPU_CORESTALLED_ST, and the RTC watchdog (RWDT).
//
// A software reset of HP core 0 or a watchdog reset records its ESP-IDF
// reset reason for both cores and resets the machine; LP storage (reset
// reason hints, RTC scratch) is kept. A machine reset while the recorded
// cause is POWERON (power-on, EN pin, a monitor `machine Reset`) is a chip
// reset: LP storage returns to its presets too.
//
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.CPU;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public interface IEmbrEspResetController
    {
        void SystemReset(uint cause, string why);
    }

    public sealed class EmbrEspWdt
    {
        public EmbrEspWdt(IMachine machine, string name, Action<int> onAction, Action<bool> onInterrupt)
        {
            this.machine = machine;
            this.name = name;
            this.onAction = onAction;
            this.onInterrupt = onInterrupt;
        }

        public const uint Key = 0x50D83AA1;

        public bool Unlocked { get; set; }

        // config: enable flag, four 3-bit stage actions, four stage holds in ticks.
        public void Configure(bool enabled, int[] actions, uint[] holds, double tickSeconds)
        {
            this.enabled = enabled;
            Array.Copy(actions, this.actions, 4);
            Array.Copy(holds, this.holds, 4);
            this.tickSeconds = tickSeconds;
            Restart();
        }

        // A feed only moves the deadline: at most one action is ever pending,
        // however often firmware feeds (a loop that feeds on every pass would
        // otherwise queue millions of stale actions and stall the emulation).
        public void Feed()
        {
            if(!enabled)
            {
                return;
            }
            StartStage(FirstStage(0));
        }

        public void Stop()
        {
            enabled = false;
            generation++;
            scheduled = false;
        }

        private void Restart()
        {
            generation++;
            scheduled = false;
            if(!enabled)
            {
                return;
            }
            StartStage(FirstStage(0));
        }

        private int FirstStage(int from)
        {
            var stage = from;
            while(stage <= 3 && actions[stage] == 0)
            {
                stage++;
            }
            return stage;
        }

        private void StartStage(int next)
        {
            stage = next;
            if(stage > 3)
            {
                return;
            }
            deadline = Now() + Math.Max(holds[stage], 1U) * tickSeconds;
            if(scheduled && scheduledAt > deadline)
            {
                // The pending action would come too late for this stage.
                generation++;
                scheduled = false;
            }
            Schedule();
        }

        private void Schedule()
        {
            if(scheduled)
            {
                return;
            }
            scheduled = true;
            scheduledAt = deadline;
            var gen = generation;
            var us = (ulong)Math.Max(1.0, Math.Ceiling((deadline - Now()) * 1e6));
            machine.ScheduleAction(TimeInterval.FromMicroseconds(us), _ => OnTimer(gen));
        }

        private void OnTimer(ulong gen)
        {
            if(gen != generation)
            {
                return;
            }
            scheduled = false;
            if(!enabled || stage > 3)
            {
                return;
            }
            if(Now() < deadline - 1e-6)
            {
                Schedule();
                return;
            }
            var action = actions[stage];
            if(action == 1)
            {
                machine.Log(LogLevel.Info, "{0}: stage {1} timeout: interrupt", name, stage);
                onInterrupt(true);
                StartStage(FirstStage(stage + 1));
            }
            else
            {
                machine.Log(LogLevel.Info, "{0}: stage {1} timeout: reset action {2}", name, stage, action);
                generation++;
                stage = 4;
                onAction(action);
            }
        }

        private double Now() => machine.ElapsedVirtualTime.TimeElapsed.TotalSeconds;

        private readonly IMachine machine;
        private readonly string name;
        private readonly Action<int> onAction;
        private readonly Action<bool> onInterrupt;
        private readonly int[] actions = new int[4];
        private readonly uint[] holds = new uint[4];
        private double tickSeconds = 1.0 / 136000;
        private bool enabled;
        private ulong generation;
        private bool scheduled;
        private double scheduledAt;
        private double deadline;
        private int stage = 4;
    }

    public class EmbrEspP4Lp : EmbrEspRegs, IEmbrEspResetController
    {
        public EmbrEspP4Lp(IMachine machine, RiscV32 cpu0, RiscV32 cpu1, EmbrEspP4HpSystem hpSystem,
                           uint slowClockHz = 136000) : base(machine, 0x20000)
        {
            this.machine = machine;
            this.cpu0 = cpu0;
            this.cpu1 = cpu1;
            this.hpSystem = hpSystem;
            this.slowClockHz = slowClockHz;
            Interrupt = new GPIO();
            rwdt = new EmbrEspWdt(machine, "rwdt", RwdtAction, level =>
            {
                if(level)
                {
                    Poke(LpWdtIntRaw, Peek(LpWdtIntRaw) | LpWdtInt);
                }
                UpdateInterrupt();
            });
        }

        public GPIO Interrupt { get; }

        // Values of LP_CLKRST_RESET_CAUSE for the twin's reset kinds.
        public static uint CauseFor(uint reason) => (reason << 7) | (reason << 14);

        public void SystemReset(uint reason, string why)
        {
            this.Log(LogLevel.Info, "system reset: {0} (reason 0x{1:X2})", why, reason);
            Poke(ResetCause, CauseFor(reason));
            rwdt.Stop();
            machine.RequestReset();
        }

        public override void Reset()
        {
            var core0Cause = (Peek(ResetCause) >> 7) & 0x3F;
            if(core0Cause == PowerOn)
            {
                base.Reset();     // chip reset: the LP domain too
            }
            rwdt.Stop();
            Poke(LpWdtWprotect, 0);
            rwdt.Unlocked = false;
            stalled[0] = stalled[1] = false;
            hpSystem.SetStalled(0, false);
            hpSystem.SetStalled(1, false);
            UpdateInterrupt();
        }

        public override void WriteDoubleWord(long offset, uint value)
        {
            if(offset >= LpWdtBase && offset < LpWdtBase + 0x20 && offset != LpWdtWprotect && !rwdt.Unlocked)
            {
                return;   // write-protected
            }
            if(offset == ResetCause && (value & 0xFE000000U) == 0)
            {
                // Firmware only writes the *_CLR bits; a plain value comes from the
                // twin (monitor, USB host "reset"): record it as the next reset's cause.
                Poke(ResetCause, value);
                return;
            }
            if(offset == ResetCause)
            {
                // *_CLR bits clear the cause/flag fields; the cause itself is read-only.
                var cur = Peek(ResetCause);
                if((value & (1U << 28)) != 0) { cur &= ~(0x3FU << 7); }
                if((value & (1U << 29)) != 0) { cur &= ~(1U << 13); }
                if((value & (1U << 30)) != 0) { cur &= ~(0x3FU << 14); }
                if((value & (1U << 31)) != 0) { cur &= ~(1U << 20); }
                Poke(ResetCause, cur & 0x01FFFFFF);
                return;
            }
            base.WriteDoubleWord(offset, value);
        }

        protected override void OnWrite(long offset, uint value)
        {
            switch(offset)
            {
            case HpcpuResetCtrl0:
                if((value & Core1SwReset) != 0)
                {
                    cpu1.IsHalted = true;
                    Poke(HpcpuResetCtrl0, value & ~Core1SwReset);
                }
                if((value & Core0SwReset) != 0)
                {
                    Poke(HpcpuResetCtrl0, value & ~Core0SwReset);
                    SystemReset(CpuSw, "HP core 0 software reset");
                }
                return;
            case PmuCpuSwStall:
                SetStall(0, ((value >> 24) & 0xFF) == StallCode);
                SetStall(1, ((value >> 16) & 0xFF) == StallCode);
                return;
            case LpWdtWprotect:
                rwdt.Unlocked = value == EmbrEspWdt.Key;
                return;
            case LpWdtConfig0:
            case LpWdtConfig0 + 4:
            case LpWdtConfig0 + 8:
            case LpWdtConfig0 + 12:
            case LpWdtConfig0 + 16:
                ConfigureRwdt();
                return;
            case LpWdtFeed:
                if((value & (1U << 31)) != 0)
                {
                    rwdt.Feed();
                }
                Poke(LpWdtFeed, 0);
                return;
            case LpWdtIntClr:
                Poke(LpWdtIntRaw, Peek(LpWdtIntRaw) & ~value);
                Poke(LpWdtIntClr, 0);
                UpdateInterrupt();
                return;
            case LpWdtIntEna:
                UpdateInterrupt();
                return;
            }
        }

        private void SetStall(int core, bool stall)
        {
            if(stalled[core] == stall)
            {
                return;
            }
            stalled[core] = stall;
            var cpu = core == 0 ? cpu0 : cpu1;
            if(stall)
            {
                runningBeforeStall[core] = !cpu.IsHalted;
                cpu.IsHalted = true;
            }
            else if(runningBeforeStall[core])
            {
                cpu.IsHalted = false;
            }
            hpSystem.SetStalled(core, stall);
        }

        private void ConfigureRwdt()
        {
            var cfg = Peek(LpWdtConfig0);
            var actions = new int[4];
            var holds = new uint[4];
            for(var s = 0; s < 4; s++)
            {
                actions[s] = (int)((cfg >> (28 - 3 * s)) & 0x7);
                holds[s] = Peek(LpWdtConfig0 + 4 + 4 * s);
            }
            rwdt.Configure((cfg & (1U << 31)) != 0, actions, holds, 1.0 / slowClockHz);
        }

        private void RwdtAction(int action)
        {
            switch(action)
            {
            case 2: SystemReset(CpuRwdt, "RWDT CPU reset"); break;
            case 3: SystemReset(CoreRwdt, "RWDT system reset"); break;
            default: SystemReset(SysRwdt, "RWDT RTC reset"); break;
            }
        }

        private void UpdateInterrupt()
        {
            Interrupt.Set((Peek(LpWdtIntRaw) & Peek(LpWdtIntEna) & LpWdtInt) != 0);
        }

        public const uint PowerOn = 0x01, CpuSw = 0x0C, CoreMwdt = 0x07, CpuMwdt = 0x0B;
        public const uint CoreRwdt = 0x09, CpuRwdt = 0x0D, SysRwdt = 0x10;

        private const long ResetCause = 0x1010;          // LP_CLKRST_RESET_CAUSE
        private const long HpcpuResetCtrl0 = 0x1014;     // LP_CLKRST_HPCPU_RESET_CTRL0
        private const uint Core0SwReset = 1U << 13, Core1SwReset = 1U << 29;
        private const long PmuCpuSwStall = 0x5200;       // PMU_CPU_SW_STALL
        private const uint StallCode = 0x86;
        private const long LpWdtBase = 0x6000;
        private const long LpWdtConfig0 = 0x6000, LpWdtFeed = 0x6014, LpWdtWprotect = 0x6018;
        private const long LpWdtIntRaw = 0x6024, LpWdtIntEna = 0x602C, LpWdtIntClr = 0x6030;
        private const uint LpWdtInt = 1U << 31;

        private readonly IMachine machine;
        private readonly RiscV32 cpu0;
        private readonly RiscV32 cpu1;
        private readonly EmbrEspP4HpSystem hpSystem;
        private readonly uint slowClockHz;
        private readonly EmbrEspWdt rwdt;
        private readonly bool[] stalled = new bool[2];
        private readonly bool[] runningBeforeStall = new bool[2];
    }
}
