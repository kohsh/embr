//
// Embr ESP32-S3 twin: RTC_CNTL (0x60008000) and SYSTEM (0x600C0000).
//
//  - EmbrEspS3RtcCntl: RTC_CNTL_RESET_STATE (both cores' reset causes),
//    software resets (OPTIONS0 SW_SYS_RST / SW_PROCPU_RST / SW_APPCPU_RST),
//    core stall (OPTIONS0 SW_STALL_*_C0 with SW_CPU_STALL C1), the RTC
//    watchdog (RWDT, the shared EmbrEspWdt engine) and its interrupt, and the
//    RTC timer (TIME_UPDATE latches virtual time in slow-clock ticks). The
//    RTC domain only resets on a chip reset: a system reset keeps it.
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
// A software reset of the PRO core or a watchdog reset records its ESP-IDF
// reset reason for both cores and resets the machine. A machine reset while
// the recorded cause is POWERON (power-on, EN pin, a monitor `machine
// Reset`) is a chip reset: the RTC domain returns to its presets too.
//
using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.CPU;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrEspS3RtcCntl : EmbrEspRegs, IEmbrEspResetController
    {
        public EmbrEspS3RtcCntl(IMachine machine, Xtensa cpu0, Xtensa cpu1, uint slowClockHz = 136000)
            : base(machine, 0x400)
        {
            this.machine = machine;
            this.cpu0 = cpu0;
            this.cpu1 = cpu1;
            this.slowClockHz = slowClockHz;
            Interrupt = new GPIO();
            rwdt = new EmbrEspWdt(machine, "rwdt", RwdtAction, level =>
            {
                if(level)
                {
                    Poke(IntRaw, Peek(IntRaw) | WdtInt);
                }
                UpdateInterrupt();
            });
            Poke(ResetState, CauseFor(PowerOn));
        }

        public GPIO Interrupt { get; }

        // RTC_CNTL_RESET_STATE's cause fields for both cores.
        public static uint CauseFor(uint reason) => (reason & 0x3F) | ((reason & 0x3F) << 6);

        public void SystemReset(uint reason, string why)
        {
            this.Log(LogLevel.Info, "system reset: {0} (reason 0x{1:X2})", why, reason);
            Poke(ResetState, (Peek(ResetState) & ~0xFFFU) | CauseFor(reason));
            rwdt.Stop();
            machine.RequestReset();
        }

        public override void Reset()
        {
            if((Peek(ResetState) & 0x3F) == PowerOn)
            {
                base.Reset();     // chip reset: the RTC domain too
                Poke(ResetState, CauseFor(PowerOn));
            }
            rwdt.Stop();
            Poke(WdtWprotect, 0);
            rwdt.Unlocked = false;
            stalled[0] = stalled[1] = false;
            UpdateInterrupt();
        }

        public override void WriteDoubleWord(long offset, uint value)
        {
            if(offset >= WdtConfig0 && offset <= WdtFeed && !rwdt.Unlocked)
            {
                return;   // write-protected
            }
            if(offset == ResetState)
            {
                // The cause fields are read-only to firmware, which only sets
                // the vector-select and stall-on-reset bits above them; a value
                // with nothing above the cause fields comes from the twin
                // (monitor, USB host "reset"): the next reset's cause.
                var cur = Peek(ResetState);
                Poke(ResetState, (value >> 12) == 0 && value != 0 ? value : (value & ~0xFFFU) | (cur & 0xFFFU));
                return;
            }
            base.WriteDoubleWord(offset, value);
        }

        protected override void OnWrite(long offset, uint value)
        {
            switch(offset)
            {
            case Options0:
                if((value & SwSysRst) != 0)
                {
                    Poke(Options0, value & ~SwSysRst);
                    SystemReset(RtcSwSys, "software system reset");
                    return;
                }
                if((value & SwProcpuRst) != 0)
                {
                    Poke(Options0, value & ~(SwProcpuRst | SwAppcpuRst));
                    SystemReset(RtcSwCpu, "PRO core software reset");
                    return;
                }
                if((value & SwAppcpuRst) != 0)
                {
                    cpu1.IsHalted = true;
                    Poke(Options0, value & ~SwAppcpuRst);
                }
                UpdateStall();
                return;
            case SwCpuStall:
                UpdateStall();
                return;
            case TimeUpdate:
                if((value & (1U << 31)) != 0)
                {
                    var ticks = (ulong)(machine.ElapsedVirtualTime.TimeElapsed.TotalSeconds * slowClockHz);
                    Poke(TimeLow0, (uint)ticks);
                    Poke(TimeHigh0, (uint)(ticks >> 32) & 0xFFFF);
                }
                return;
            case WdtWprotect:
                rwdt.Unlocked = value == EmbrEspWdt.Key;
                return;
            case WdtConfig0:
            case WdtConfig0 + 4:
            case WdtConfig0 + 8:
            case WdtConfig0 + 12:
            case WdtConfig0 + 16:
                ConfigureRwdt();
                return;
            case WdtFeed:
                if((value & (1U << 31)) != 0)
                {
                    rwdt.Feed();
                }
                Poke(WdtFeed, 0);
                return;
            case IntClr:
                Poke(IntRaw, Peek(IntRaw) & ~value);
                Poke(IntClr, 0);
                UpdateInterrupt();
                return;
            case IntEna:
                UpdateInterrupt();
                return;
            }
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
        }

        private void ConfigureRwdt()
        {
            var cfg = Peek(WdtConfig0);
            var actions = new int[4];
            var holds = new uint[4];
            for(var s = 0; s < 4; s++)
            {
                actions[s] = (int)((cfg >> (28 - 3 * s)) & 0x7);
                holds[s] = Peek(WdtConfig0 + 4 + 4 * s);
            }
            rwdt.Configure((cfg & (1U << 31)) != 0, actions, holds, 1.0 / slowClockHz);
        }

        private void RwdtAction(int action)
        {
            switch(action)
            {
            case 2: SystemReset(EmbrEspP4Lp.CpuRwdt, "RWDT CPU reset"); break;
            case 3: SystemReset(EmbrEspP4Lp.CoreRwdt, "RWDT system reset"); break;
            default: SystemReset(EmbrEspP4Lp.SysRwdt, "RWDT RTC reset"); break;
            }
        }

        private void UpdateInterrupt()
        {
            Interrupt.Set((Peek(IntRaw) & Peek(IntEna) & WdtInt) != 0);
            Poke(IntSt, Peek(IntRaw) & Peek(IntEna));
        }

        public const uint PowerOn = 0x01, RtcSwSys = 0x03, RtcSwCpu = 0x0C;

        private const long Options0 = 0x00, TimeUpdate = 0x0C, TimeLow0 = 0x10, TimeHigh0 = 0x14, ResetState = 0x38;
        private const long IntEna = 0x40, IntRaw = 0x44, IntSt = 0x48, IntClr = 0x4C;
        private const long WdtConfig0 = 0x98, WdtFeed = 0xAC, WdtWprotect = 0xB0, SwCpuStall = 0xBC;
        private const uint SwSysRst = 1U << 31, SwProcpuRst = 1U << 5, SwAppcpuRst = 1U << 4;
        private const uint WdtInt = 1U << 3;

        private readonly IMachine machine;
        private readonly Xtensa cpu0;
        private readonly Xtensa cpu1;
        private readonly uint slowClockHz;
        private readonly EmbrEspWdt rwdt;
        private readonly bool[] stalled = new bool[2];
        private readonly bool[] runningBeforeStall = new bool[2];
    }

    public class EmbrEspS3Regi2c : EmbrEspRegs
    {
        public EmbrEspS3Regi2c(IMachine machine) : base(machine, 0x100)
        {
        }

        // Analog register `reg` of block `slave` reads with `mask` set.
        public void ForceAnalogBits(uint slave, uint reg, uint mask)
        {
            forced[Key(slave, reg)] = (byte)mask;
        }

        public override void Reset()
        {
            base.Reset();
            analog.Clear();
        }

        protected override void OnWrite(long offset, uint value)
        {
            if(offset != Ctrl0 && offset != Ctrl1)
            {
                return;
            }
            var key = Key(value & 0xFF, (value >> 8) & 0xFF);
            if((value & Wr) != 0)
            {
                analog[key] = (byte)(value >> 16);
            }
            analog.TryGetValue(key, out var data);
            forced.TryGetValue(key, out var force);
            Poke(offset, (value & 0xFFFF) | (uint)(data | force) << 16);   // done: BUSY clear
        }

        private static uint Key(uint slave, uint reg) => (slave & 0xFF) << 8 | (reg & 0xFF);

        private const long Ctrl0 = 0x00, Ctrl1 = 0x04;
        private const uint Wr = 1U << 24;

        private readonly Dictionary<uint, byte> analog = new Dictionary<uint, byte>();
        private readonly Dictionary<uint, byte> forced = new Dictionary<uint, byte>();
    }

    public class EmbrEspS3System : EmbrEspRegs, INumberedGPIOOutput
    {
        public EmbrEspS3System(IMachine machine, Xtensa core0, Xtensa core1, EmbrEspSpiFlash flash = null,
                               uint resetVector = 0x40000400, ulong romBase = 0x40000000, long romSize = 0x60000,
                               long bootloaderOffset = 0x0, long partitionTable = 0x10000) : base(machine, 0x1000)
        {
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
                    core1.IsHalted = false;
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
        }

        private const long Core1Control0 = 0x00, FromCpu0 = 0x30;
        private const uint Core1Runstall = 1U << 0, Core1ClkgateEn = 1U << 1, Core1Reseting = 1U << 2;

        private readonly Xtensa core0;
        private readonly Xtensa core1;
        private readonly EmbrEspSpiFlash flash;
        private readonly uint resetVector;
        private readonly ulong romBase;
        private readonly long romSize;
        private readonly long bootloaderOffset;
        private readonly long partitionTable;
        private readonly EmbrXtensaEri eri;
        private bool running;
    }
}
