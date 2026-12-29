//
// Embr ESP32-P4 twin: the LP always-on domain (LP_SYS, LP_CLKRST, PMU, LP_WDT,
// eFuse ... at 0x50110000, 0x20000), an EmbrEspRtcDomain (EmbrEspRtc.cs):
// storage that survives system resets (the LP domain only resets on a chip
// reset), a dynamic LP_CLKRST_RESET_CAUSE, HP core software reset
// (LP_CLKRST_HPCPU_RESET_CTRL0), PMU core stall with
// HP_SYSTEM_CPU_CORESTALLED_ST, the RTC watchdog (RWDT, LP_WDT), and the analog
// blocks' registers (EmbrEspAnalogBus), which hold the PLLs' multipliers.
//
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.CPU;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrEspP4Lp : EmbrEspRtcDomain
    {
        public EmbrEspP4Lp(IMachine machine, RiscV32 cpu0, RiscV32 cpu1, EmbrEspP4HpSystem hpSystem,
                           uint slowClockHz = 136000, EmbrEspSpiFlash flash = null, EmbrUartLine console = null,
                           long partitionTable = 0x10000, uint resetVector = 0x4FC00000)
            : base(machine, cpu0, cpu1, slowClockHz, 0x20000, new EmbrEspSleepParts
            {
                TimerBit = 1U << 13, PinBit = 1U << 2, ExtBit = 1U << 12, ExtSelect = PmuExtSelect, ExtLevel = PmuExtLevel, ExtStatus = PmuExtStatus,
                Ram = new ulong[] { 0x4FF00000, 0xC0000, 0x30100000, 0x2000 },
            }, new EmbrEspRwdtRegisters
            {
                Config0 = LpWdtConfig0, Feed = LpWdtFeed, Wprotect = LpWdtWprotect, ProtectEnd = LpWdtConfig0 + 0x20,
                IntEna = LpWdtIntEna, IntRaw = LpWdtIntRaw, IntClr = LpWdtIntClr, IntSt = -1, WdtInt = LpWdtInt,
            })
        {
            this.hpSystem = hpSystem;
            if(flash != null && console != null)
            {
                quickBootLog = new EmbrEspQuickBootLog(cpu0, flash, partitionTable, console);
                cpu0.AddHook(resetVector, (cpu, pc) => quickBootLog.Start());
            }
        }

        // The app entries whose first instruction ends the quick boot log (EmbrEspQuickBootLog).
        public string BootLogEntries => quickBootLog?.Entries ?? "";

        // Values of LP_CLKRST_RESET_CAUSE for the twin's reset kinds.
        private readonly EmbrEspQuickBootLog quickBootLog;

        public static uint CauseFor(uint reason) => (reason << 7) | (reason << 14);

        protected override long ResetCauseRegister => ResetCause;

        protected override uint RecordedCause() => (Peek(ResetCause) >> 7) & 0x3F;

        protected override void RecordCause(uint reason)
        {
            Poke(ResetCause, CauseFor(reason));
        }

        protected override void WriteResetCause(uint value)
        {
            if((value & 0xFE000000U) == 0)
            {
                // Firmware only writes the *_CLR bits; a plain value comes from the
                // twin (monitor, USB host "reset"): record it as the next reset's cause.
                Poke(ResetCause, value);
                return;
            }
            // *_CLR bits clear the cause/flag fields; the cause itself is read-only.
            var cur = Peek(ResetCause);
            if((value & (1U << 28)) != 0) { cur &= ~(0x3FU << 7); }
            if((value & (1U << 29)) != 0) { cur &= ~(1U << 13); }
            if((value & (1U << 30)) != 0) { cur &= ~(0x3FU << 14); }
            if((value & (1U << 31)) != 0) { cur &= ~(1U << 20); }
            Poke(ResetCause, cur & 0x01FFFFFF);
        }

        public override void WriteDoubleWord(long offset, uint value)
        {
            // Before the bit clears itself (ClearOnWrite).
            if(offset == TimerUpdate && (value & (1U << 28)) != 0)
            {
                var ticks = Sleep.Ticks;
                Poke(TimerBuffer + 8, Peek(TimerBuffer));
                Poke(TimerBuffer + 12, Peek(TimerBuffer + 4));
                Poke(TimerBuffer, (uint)ticks);
                Poke(TimerBuffer + 4, (uint)(ticks >> 32) & 0xFFFF);
            }
            base.WriteDoubleWord(offset, value);
        }

        protected override void OnDomainWrite(long offset, uint value)
        {
            switch(offset)
            {
            case HpcpuResetCtrl0:
                if((value & Core1SwReset) != 0)
                {
                    Core1.IsHalted = true;
                    Poke(HpcpuResetCtrl0, value & ~Core1SwReset);
                }
                if((value & Core0SwReset) != 0)
                {
                    Poke(HpcpuResetCtrl0, value & ~Core0SwReset);
                    SystemReset(EmbrEspResetReason.CpuSw, "HP core 0 software reset");
                }
                return;
            case PmuCpuSwStall:
                SetStall(0, ((value >> 24) & 0xFF) == StallCode);
                SetStall(1, ((value >> 16) & 0xFF) == StallCode);
                return;
            case TimerTarget:
            case TimerTarget + 4:
                var high = Peek(TimerTarget + 4);
                Sleep.SetAlarm((high & (1U << 31)) != 0 ? ((ulong)(high & 0xFFFF) << 32) | Peek(TimerTarget) : (ulong?)null);
                return;
            case PmuSleepRequest:
                Poke(PmuSleepRequest, value & ~(1U << 31));
                if((value & (1U << 31)) != 0)
                {
                    Sleep.Request(Peek(PmuWakeEnable) & 0x7FFFFFFF, (Peek(PmuRejectEnable) >> 31) != 0 ? Peek(PmuRejectEnable) & 0x7FFFFFFF : 0U,
                                  (Peek(PmuSleepPower) & TopOff) != 0);
                }
                return;
            case PmuExtControl:
                if((value & (1U << 30)) != 0)
                {
                    Poke(PmuExtStatus, 0);
                }
                return;
            case PmuRejectClear:
                Poke(PmuRejectClear, value & ~(1U << 31));
                if((value & (1U << 31)) != 0)
                {
                    Poke(PmuRejectCause, 0);
                }
                return;
            case PmuIntClr:
                Poke(PmuIntRaw, Peek(PmuIntRaw) & ~value);
                Poke(PmuIntClr, 0);
                return;
            case AnalogCtrl0:
            case AnalogCtrl1:
                Poke(offset, analog.Access(value));
                return;
            }
        }

        protected override void OnWake(uint cause)
        {
            Poke(PmuWakeCause, cause);
            Poke(PmuIntRaw, Peek(PmuIntRaw) | (1U << 31));
        }

        protected override void OnReject(uint cause)
        {
            Poke(PmuRejectCause, cause);
            Poke(PmuIntRaw, Peek(PmuIntRaw) | (1U << 30));
        }

        protected override void OnChipReset()
        {
            analog.Reset();
        }

        protected override void OnStallChanged(int core, bool stall)
        {
            hpSystem.SetStalled(core, stall);
        }

        private const long ResetCause = 0x1010;          // LP_CLKRST_RESET_CAUSE
        private const long HpcpuResetCtrl0 = 0x1014;     // LP_CLKRST_HPCPU_RESET_CTRL0
        private const uint Core0SwReset = 1U << 13, Core1SwReset = 1U << 29;
        private const long PmuCpuSwStall = 0x5200;       // PMU_CPU_SW_STALL
        private const uint StallCode = 0x86;
        private const long TimerTarget = 0x2000, TimerUpdate = 0x2010, TimerBuffer = 0x2014;
        private const long PmuSleepRequest = 0x5120, PmuRejectEnable = 0x5124, PmuWakeEnable = 0x5128, PmuRejectClear = 0x5130;
        private const long PmuExtLevel = 0x51E8, PmuExtSelect = 0x51EC, PmuExtStatus = 0x51F0, PmuExtControl = 0x51F4;
        private const long PmuSleepPower = 0x5068;       // PMU_HP_SLEEP_DIG_POWER
        private const uint TopOff = 1U << 31;
        private const long PmuWakeCause = 0x5144, PmuRejectCause = 0x5148, PmuIntRaw = 0x5164, PmuIntClr = 0x5170;
        private const long AnalogCtrl0 = 0x14000, AnalogCtrl1 = 0x14004;   // I2C_ANA_MST_I2C0/1_CTRL
        private readonly EmbrEspAnalogBus analog = new EmbrEspAnalogBus();
        private const long LpWdtConfig0 = 0x6000, LpWdtFeed = 0x6014, LpWdtWprotect = 0x6018;
        private const long LpWdtIntRaw = 0x6024, LpWdtIntEna = 0x602C, LpWdtIntClr = 0x6030;
        private const uint LpWdtInt = 1U << 31;

        private readonly EmbrEspP4HpSystem hpSystem;
    }
}
