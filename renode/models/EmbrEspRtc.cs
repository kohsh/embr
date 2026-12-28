//
// Embr ESP twins: what the ESP32-P4 LP domain (EmbrEspP4Lp) and the ESP32-S3
// RTC_CNTL (EmbrEspS3RtcCntl) share, and the watchdog engine the timer groups
// use too.
//
//  - IEmbrEspResetController: a system reset with an ESP-IDF reset reason
//    (EmbrEspResetReason).
//  - EmbrEspWdt: a four-stage watchdog (OFF / INT / RESET_CPU /
//    RESET_SYSTEM / RESET_RTC per stage) on virtual time, write-protected by
//    the 0x50D83AA1 key, fed by FEED.
//  - EmbrEspRtcDomain: the always-on domain both chips have: storage that
//    only a chip reset clears, the recorded reset cause, core stall, and the
//    RTC watchdog (RWDT) with its write protection and interrupt. A chip
//    model gives its register map (EmbrEspRwdtRegisters) and its reset-cause
//    register's format, and handles its own registers in OnDomainWrite.
//
// A software reset or a watchdog reset records its ESP-IDF reset reason for
// both cores and resets the machine; the domain's storage is kept. A machine
// reset while the recorded cause is POWERON (power-on, EN pin, a monitor
// `machine Reset`) is a chip reset: the domain returns to its presets too.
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

    // ESP-IDF's reset reasons (soc/reset_reasons.h) the twins record.
    public static class EmbrEspResetReason
    {
        public const uint PowerOn = 0x01, CoreSw = 0x03, DeepSleep = 0x05, CoreMwdt = 0x07, CoreRwdt = 0x09;
        public const uint CpuMwdt = 0x0B, CpuSw = 0x0C, CpuRwdt = 0x0D, SysRwdt = 0x10;
    }

    public sealed class EmbrEspWdt
    {
        public EmbrEspWdt(IMachine machine, string name, Action<int> onAction, Action<bool> onInterrupt)
        {
            this.machine = machine;
            this.name = name;
            this.onAction = onAction;
            this.onInterrupt = onInterrupt;
            clock = new EmbrEspPausableClock(machine);
        }

        public void Freeze()
        {
            clock.Freeze();
            generation++;
            scheduled = false;
        }

        public void Thaw()
        {
            clock.Thaw();
            if(enabled && stage <= 3)
            {
                Schedule();
            }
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
            if(scheduled || clock.IsFrozen)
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
                machine.Log(LogLevel.Info, "{0}: stage {1} timeout: interrupt at {2}", name, stage,
                    string.Join(", ", System.Linq.Enumerable.Select(machine.SystemBus.GetCPUs(), cpu => cpu.GetName() + " " + cpu.PC)));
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

        private double Now() => clock.Seconds;

        private readonly IMachine machine;
        private readonly EmbrEspPausableClock clock;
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

    // Where a chip keeps its RTC watchdog and the domain's interrupt.
    public struct EmbrEspRwdtRegisters
    {
        public long Config0;      // CONFIG0, then the four stage holds
        public long Feed;
        public long Wprotect;
        public long ProtectEnd;   // [Config0, ProtectEnd) but Wprotect is key-protected
        public long IntEna;
        public long IntRaw;
        public long IntClr;
        public long IntSt;        // -1: none
        public uint WdtInt;       // the RWDT's interrupt bit
    }

    public abstract class EmbrEspRtcDomain : EmbrEspRegs, IEmbrEspResetController, IEmbrEspStandsStill, IEmbrEspSleeper
    {
        protected EmbrEspRtcDomain(IMachine machine, ICPU cpu0, ICPU cpu1, uint slowClockHz, long size,
                                   EmbrEspSleepParts sleepParts, EmbrEspRwdtRegisters rwdtRegisters) : base(machine, size)
        {
            this.machine = machine;
            this.cpu0 = cpu0;
            this.cpu1 = cpu1;
            Sleep = new EmbrEspSleep(machine, this, sleepParts, OnWake, OnReject) { SlowHz = slowClockHz };
            regs = rwdtRegisters;
            extStatus = sleepParts.ExtStatus;
            Interrupt = new GPIO();
            rwdt = new EmbrEspWdt(machine, "rwdt", RwdtAction, level =>
            {
                if(level)
                {
                    Poke(regs.IntRaw, Peek(regs.IntRaw) | regs.WdtInt);
                }
                UpdateInterrupt();
            });
        }

        public GPIO Interrupt { get; }

        // What the slow clock really runs at, and how long the chip takes to wake.
        public uint SlowHz { get => Sleep.SlowHz; set => Sleep.SlowHz = value; }
        public uint WakeUs { get => Sleep.WakeUs; set => Sleep.WakeUs = value; }

        public uint PressUs { get => Sleep.PressUs; set => Sleep.PressUs = value; }

        // The RTC watchdog goes on in sleep, unless the program has said that it shouldn't.
        public void Freeze()
        {
            if((Peek(regs.Config0) & PauseInSleep) != 0)
            {
                rwdt.Freeze();
            }
        }

        public void Thaw()
        {
            rwdt.Thaw();
        }

        protected EmbrEspSleep Sleep { get; }

        protected abstract void OnWake(uint cause);
        protected abstract void OnReject(uint cause);

        public void SetWokenPins(uint pins)
        {
            Poke(extStatus, pins);
        }

        public void EndDeepSleep()
        {
            SystemReset(EmbrEspResetReason.DeepSleep, "the end of a deep sleep");
        }

        public void SystemReset(uint reason, string why)
        {
            this.Log(LogLevel.Info, "system reset: {0} (reason 0x{1:X2})", why, reason);
            RecordCause(reason);
            rwdt.Stop();
            machine.RequestReset();
        }

        public override void Reset()
        {
            if(RecordedCause() == EmbrEspResetReason.PowerOn)
            {
                base.Reset();     // chip reset: the domain too
                OnChipReset();
            }
            rwdt.Stop();
            Sleep.Reset();
            Sleep.Release();
            Poke(regs.Wprotect, 0);
            rwdt.Unlocked = false;
            stalled[0] = stalled[1] = false;
            OnStallChanged(0, false);
            OnStallChanged(1, false);
            UpdateInterrupt();
        }

        public override void WriteDoubleWord(long offset, uint value)
        {
            if(offset >= regs.Config0 && offset < regs.ProtectEnd && offset != regs.Wprotect && !rwdt.Unlocked)
            {
                return;   // write-protected
            }
            if(offset == ResetCauseRegister)
            {
                WriteResetCause(value);
                return;
            }
            base.WriteDoubleWord(offset, value);
        }

        // The reset-cause register, its core 0 cause, recording a cause, and
        // a write to it (firmware's clear bits, or the twin's next cause).
        protected abstract long ResetCauseRegister { get; }
        protected abstract uint RecordedCause();
        protected abstract void RecordCause(uint reason);
        protected abstract void WriteResetCause(uint value);

        // A chip's own registers (OnWrite handles the RWDT's).
        protected abstract void OnDomainWrite(long offset, uint value);

        // After a chip reset restored the presets.
        protected virtual void OnChipReset()
        {
        }

        // After core @p core stalled or resumed.
        protected virtual void OnStallChanged(int core, bool stall)
        {
        }

        protected ICPU Core1 => cpu1;

        protected override void OnWrite(long offset, uint value)
        {
            if(offset == regs.Wprotect)
            {
                rwdt.Unlocked = value == EmbrEspWdt.Key;
            }
            else if(offset >= regs.Config0 && offset <= regs.Config0 + 16 && (offset - regs.Config0) % 4 == 0)
            {
                ConfigureRwdt();
            }
            else if(offset == regs.Feed)
            {
                if((value & (1U << 31)) != 0)
                {
                    rwdt.Feed();
                }
                Poke(regs.Feed, 0);
            }
            else if(offset == regs.IntClr)
            {
                Poke(regs.IntRaw, Peek(regs.IntRaw) & ~value);
                Poke(regs.IntClr, 0);
                UpdateInterrupt();
            }
            else if(offset == regs.IntEna)
            {
                UpdateInterrupt();
            }
            else
            {
                OnDomainWrite(offset, value);
            }
        }

        protected void SetStall(int core, bool stall)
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
            OnStallChanged(core, stall);
        }

        private void ConfigureRwdt()
        {
            var cfg = Peek(regs.Config0);
            var actions = new int[4];
            var holds = new uint[4];
            for(var s = 0; s < 4; s++)
            {
                actions[s] = (int)((cfg >> (28 - 3 * s)) & 0x7);
                holds[s] = Peek(regs.Config0 + 4 + 4 * s);
            }
            rwdt.Configure((cfg & (1U << 31)) != 0, actions, holds, 1.0 / SlowHz);
        }

        private void RwdtAction(int action)
        {
            switch(action)
            {
            case 2: SystemReset(EmbrEspResetReason.CpuRwdt, "RWDT CPU reset"); break;
            case 3: SystemReset(EmbrEspResetReason.CoreRwdt, "RWDT system reset"); break;
            default: SystemReset(EmbrEspResetReason.SysRwdt, "RWDT RTC reset"); break;
            }
        }

        private void UpdateInterrupt()
        {
            Interrupt.Set((Peek(regs.IntRaw) & Peek(regs.IntEna) & regs.WdtInt) != 0);
            if(regs.IntSt >= 0)
            {
                Poke(regs.IntSt, Peek(regs.IntRaw) & Peek(regs.IntEna));
            }
        }

        protected readonly IMachine machine;
        private const uint PauseInSleep = 1U << 9;
        private readonly long extStatus;
        private readonly ICPU cpu0;
        private readonly ICPU cpu1;
        private readonly EmbrEspRwdtRegisters regs;
        private readonly EmbrEspWdt rwdt;
        private readonly bool[] stalled = new bool[2];
        private readonly bool[] runningBeforeStall = new bool[2];
    }
}
