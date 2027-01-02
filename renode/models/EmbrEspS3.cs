//
// Embr ESP32-S3 twin: RTC_CNTL (0x60008000) and SYSTEM (0x600C0000).
//
//  - EmbrEspS3RtcCntl: the RTC domain, an EmbrEspRtcDomain (EmbrEspRtc.cs):
//    RTC_CNTL_RESET_STATE (both cores' reset causes), software resets
//    (OPTIONS0 SW_SYS_RST / SW_PROCPU_RST / SW_APPCPU_RST), core stall
//    (OPTIONS0 SW_STALL_*_C0 with SW_CPU_STALL C1), the RTC watchdog (RWDT)
//    and its interrupt, and the RTC timer (TIME_UPDATE latches virtual time
//    in slow-clock ticks). The RTC domain only resets on a chip reset: a
//    system reset keeps it.
//  - EmbrEspS3Regi2c: the analog I2C host (I2C_MST, 0x6000E000) behind the
//    ROM's rom_i2c_readReg / rom_i2c_writeReg, over a store of analog
//    registers; ForceAnalogBits sets the done flags start-up code waits on.
//  - EmbrEspS3System: SYSTEM_CORE_1_CONTROL_0 holds the APP core in reset
//    until firmware clears RESETING (and RUNSTALL with the clock gate on),
//    then starts it at the ROM's reset vector; CPU_INTR_FROM_CPU_0..3 drive
//    the cross-core interrupt sources. Whenever a core starts at the reset
//    vector it gets its PRID (core 0 0xCDCD, core 1 0xABAB: ESP-IDF reads
//    the core ID from bit 13; Renode leaves PRID 0), and core 0's start
//    rescans the code for RER / WER (EmbrXtensaEri).
//
using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.CPU;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrEspS3RtcCntl : EmbrEspRtcDomain
    {
        public EmbrEspS3RtcCntl(IMachine machine, Xtensa cpu0, Xtensa cpu1, uint slowClockHz = 136000)
            : base(machine, cpu0, cpu1, slowClockHz, 0x400, new EmbrEspSleepParts
            {
                TimerBit = 1U << 3, PinBit = 1U << 2, ExtBit = 1U << 1, ExtSelect = ExtSelect, ExtLevel = ExtConfig, IsOneLevel = true, ExtStatus = ExtStatus,
                Ram = new ulong[] { 0x40370000, 0x8000, 0x40378000, 0x68000, 0x3FCF0000, 0x10000 },
            }, new EmbrEspRwdtRegisters
            {
                Config0 = WdtConfig0, Feed = WdtFeed, Wprotect = WdtWprotect, ProtectEnd = WdtFeed + 1,
                IntEna = IntEna, IntRaw = IntRaw, IntClr = IntClr, IntSt = IntSt, WdtInt = WdtInt,
            })
        {
            Poke(ResetState, CauseFor(EmbrEspResetReason.PowerOn));
        }

        // RTC_CNTL_RESET_STATE's cause fields for both cores.
        public static uint CauseFor(uint reason) => (reason & 0x3F) | ((reason & 0x3F) << 6);

        protected override long ResetCauseRegister => ResetState;

        protected override uint RecordedCause() => Peek(ResetState) & 0x3F;

        protected override void RecordCause(uint reason)
        {
            Poke(ResetState, (Peek(ResetState) & ~0xFFFU) | CauseFor(reason));
        }

        protected override void OnChipReset()
        {
            Poke(ResetState, CauseFor(EmbrEspResetReason.PowerOn));
        }

        protected override void WriteResetCause(uint value)
        {
            // The cause fields are read-only to firmware, which only sets
            // the vector-select and stall-on-reset bits above them; a value
            // with nothing above the cause fields comes from the twin
            // (monitor, USB host "reset"): the next reset's cause.
            var cur = Peek(ResetState);
            Poke(ResetState, (value >> 12) == 0 && value != 0 ? value : (value & ~0xFFFU) | (cur & 0xFFFU));
        }

        public override void WriteDoubleWord(long offset, uint value)
        {
            // Before the bit clears itself (ClearOnWrite).
            if(offset == TimeUpdate && (value & (1U << 31)) != 0)
            {
                var ticks = Sleep.Ticks;
                Poke(TimeLow0, (uint)ticks);
                Poke(TimeHigh0, (uint)(ticks >> 32) & 0xFFFF);
            }
            base.WriteDoubleWord(offset, value);
        }

        protected override void OnDomainWrite(long offset, uint value)
        {
            switch(offset)
            {
            case Options0:
                if((value & SwSysRst) != 0)
                {
                    Poke(Options0, value & ~SwSysRst);
                    SystemReset(EmbrEspResetReason.CoreSw, "software system reset");
                    return;
                }
                if((value & SwProcpuRst) != 0)
                {
                    Poke(Options0, value & ~(SwProcpuRst | SwAppcpuRst));
                    SystemReset(EmbrEspResetReason.CpuSw, "PRO core software reset");
                    return;
                }
                if((value & SwAppcpuRst) != 0)
                {
                    Core1.IsHalted = true;
                    Poke(Options0, value & ~SwAppcpuRst);
                }
                UpdateStall();
                return;
            case SwCpuStall:
                UpdateStall();
                return;
            case ExtSelect:
                Poke(ExtSelect, value & ExtPins); // Its other bit clears the status
                if((value & ~ExtPins) != 0)
                {
                    Poke(ExtStatus, 0);
                }
                return;
            case SleepTimer0:
            case SleepTimer1:
                var high = Peek(SleepTimer1);
                Sleep.SetAlarm((high & (1U << 16)) != 0 ? ((ulong)(high & 0xFFFF) << 32) | Peek(SleepTimer0) : (ulong?)null);
                return;
            case State0:
                Poke(State0, value & ~(SleepEnable | RejectCauseClear));
                if((value & RejectCauseClear) != 0)
                {
                    Poke(RejectCause, 0);
                }
                if((value & SleepEnable) != 0)
                {
                    var reject = Peek(RejectConfig);
                    Sleep.Request(Peek(WakeState) >> 15, (reject & (1U << 30)) != 0 ? (reject >> 12) & 0x3FFFF : 0U,
                                  (Peek(DigitalPower) & CoreOff) != 0);
                }
                return;
            }
        }

        protected override void OnWake(uint cause)
        {
            Poke(WakeCause, cause);
            Poke(IntRaw, Peek(IntRaw) | SleepWakeInt);
        }

        protected override void OnReject(uint cause)
        {
            Poke(RejectCause, cause);
            Poke(IntRaw, Peek(IntRaw) | SleepRejectInt);
        }

        // A core stalls while OPTIONS0's C0 field holds 2 and SW_CPU_STALL's
        // C1 field holds 0x21 (esp_cpu_stall()).
        private void UpdateStall()
        {
            var options = Peek(Options0);
            var c1 = Peek(SwCpuStall);
            SetStall(0, ((options >> 2) & 0x3) == 2 && ((c1 >> 26) & 0x3F) == 0x21);
            SetStall(1, (options & 0x3) == 2 && ((c1 >> 20) & 0x3F) == 0x21);
        }

        private const long Options0 = 0x00, TimeUpdate = 0x0C, TimeLow0 = 0x10, TimeHigh0 = 0x14, ResetState = 0x38;
        private const long IntEna = 0x40, IntRaw = 0x44, IntSt = 0x48, IntClr = 0x4C;
        private const long WdtConfig0 = 0x98, WdtFeed = 0xAC, WdtWprotect = 0xB0, SwCpuStall = 0xBC;
        private const uint SwSysRst = 1U << 31, SwProcpuRst = 1U << 5, SwAppcpuRst = 1U << 4;
        private const uint WdtInt = 1U << 3;
        private const long SleepTimer0 = 0x04, SleepTimer1 = 0x08, State0 = 0x18, WakeState = 0x3C, RejectConfig = 0x68;
        private const long ExtConfig = 0x64, DigitalPower = 0x90, ExtSelect = 0xE0, ExtStatus = 0xE4;
        private const uint ExtPins = 0x3FFFFF, CoreOff = 1U << 31;
        private const long RejectCause = 0x128, WakeCause = 0x130;
        private const uint SleepEnable = 1U << 31, RejectCauseClear = 1U << 1, SleepWakeInt = 1U << 0, SleepRejectInt = 1U << 1;
    }

    public class EmbrEspS3Regi2c : EmbrEspRegs
    {
        public EmbrEspS3Regi2c(IMachine machine) : base(machine, 0x100)
        {
        }

        // Analog register `reg` of block `slave` reads with `mask` set.
        public void ForceAnalogBits(uint slave, uint reg, uint mask) => analog.Force(slave, reg, mask);

        public override void Reset()
        {
            base.Reset();
            analog.Reset();
        }

        protected override void OnWrite(long offset, uint value)
        {
            if(offset == Ctrl0 || offset == Ctrl1)
            {
                Poke(offset, analog.Access(value));
            }
        }

        private const long Ctrl0 = 0x00, Ctrl1 = 0x04;

        private readonly EmbrEspAnalogBus analog = new EmbrEspAnalogBus();
    }

    public class EmbrEspS3System : EmbrEspRegs, INumberedGPIOOutput
    {
        public EmbrEspS3System(IMachine machine, Xtensa core0, Xtensa core1, EmbrEspSpiFlash flash = null,
                               uint resetVector = 0x40000400, ulong romBase = 0x40000000, long romSize = 0x60000,
                               long bootloaderOffset = 0x0, long partitionTable = 0x10000, EmbrUartLine console = null)
            : base(machine, 0x1000)
        {
            this.machine = machine;
            quickBootLog = console != null && flash != null ? new EmbrEspQuickBootLog(core0, flash, partitionTable, console) : null;
            this.core0 = core0;
            this.core1 = core1;
            this.flash = flash;
            this.resetVector = resetVector;
            this.romBase = romBase;
            this.romSize = romSize;
            this.bootloaderOffset = bootloaderOffset;
            this.partitionTable = partitionTable;
            eri = new EmbrXtensaEri(machine, new[] { core0, core1 });
            core0.AddHook(resetVector, (cpu, pc) => OnCoreStart(core0, 0xCDCD));
            core1.AddHook(resetVector, (cpu, pc) => OnCoreStart(core1, 0xABAB));
            var c = new Dictionary<int, IGPIO>();
            for(var i = 0; i < 4; i++)
            {
                c[i] = new GPIO();
            }
            Connections = c;
            Poke(Core1Control0, Core1Reseting);
        }

        public IReadOnlyDictionary<int, IGPIO> Connections { get; }

        public override void Reset()
        {
            base.Reset();
            Poke(Core1Control0, Core1Reseting);
            core1.IsHalted = true;
            running = false;
            foreach(var c in Connections.Values)
            {
                c.Set(false);
            }
        }

        protected override void OnWrite(long offset, uint value)
        {
            if(offset == Core1Control0)
            {
                var run = (value & Core1Reseting) == 0 && (value & Core1Runstall) == 0 && (value & Core1ClkgateEn) != 0;
                if(run && !running)
                {
                    this.Log(LogLevel.Info, "APP core released from reset");
                    // The app is starting (ESP-IDF's start_cpu0): its RER / WER
                    // sites the 2nd-stage bootloader's code disarmed apply again.
                    eri.Rearm();
                    core1.PC = resetVector;
                    EmbrEspSleep.Unhalt(machine, core1);
                }
                else if(!run && running)
                {
                    core1.IsHalted = true;
                }
                running = run;
                return;
            }
            if(offset >= FromCpu0 && offset <= FromCpu0 + 12)
            {
                Connections[(int)((offset - FromCpu0) / 4)].Set((value & 1) != 0);
            }
        }

        private void OnCoreStart(Xtensa core, uint prid)
        {
            core.PRID = RegisterValue.Create(prid, 32);
            if(core != core0)
            {
                return;
            }
            eri.Clear();
            eri.ResetRegisters();
            var found = eri.ScanBus(romBase, romSize);
            if(flash != null)
            {
                found += eri.ScanEspFlash(flash, bootloaderOffset, partitionTable);
            }
            this.Log(LogLevel.Debug, "RER/WER: {0} sites hooked", found);
            quickBootLog?.Start();
        }

        // The app entries whose first instruction ends the quick boot log (EmbrEspQuickBootLog).
        public string BootLogEntries => quickBootLog?.Entries ?? "";

        private const long Core1Control0 = 0x00, FromCpu0 = 0x30;
        private const uint Core1Runstall = 1U << 0, Core1ClkgateEn = 1U << 1, Core1Reseting = 1U << 2;

        private readonly IMachine machine;
        private readonly Xtensa core0;
        private readonly Xtensa core1;
        private readonly EmbrEspSpiFlash flash;
        private readonly uint resetVector;
        private readonly ulong romBase;
        private readonly long romSize;
        private readonly long bootloaderOffset;
        private readonly long partitionTable;
        private readonly EmbrXtensaEri eri;
        private readonly EmbrEspQuickBootLog quickBootLog;
        private bool running;
    }
}
