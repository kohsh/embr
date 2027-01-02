// RP2350 QSPI XIP flash (4 MB), QMI, BootROM, and SoC peripherals for Renode
// (ARM Cortex-M33 & Hazard3 RISC-V):
//  - EmbrRp2350Flash: 4 MB QSPI NOR flash at 0x10000000 (1024 x 4 KB sectors,
//    256-byte page programming, SRAM caller PC/LR enforcement), QMI direct/XIP
//    interface at 0x400D0000, BootROM stubs + lookup table, and Cortex-M33
//    `dcp_rcmp` / `gpioc` coprocessor trampoline.
//  - EmbrRp2350RegBlock: CLOCKS, RESETS, XOSC, PLL_SYS, PLL_USB, IO_BANK0,
//    PADS_BANK0, PADS_QSPI, PSM, SYSCFG, SYSINFO, ACCESSCTRL, XIP_CTRL, ROSC,
//    TICKS, OTP_DATA (with RP2350 4-way atomic aliases +0x1000/+0x2000/+0x3000).
//  - EmbrRp2350Sio: SIO GPIO out/oe/in, 32 hardware spinlocks, RISC-V mtime.
//  - EmbrRp2350Timer: TIMER0/TIMER1 virtual-time 64-bit counter + 4 alarms.
//  - EmbrRp2350Powman: POWMAN_CHIP_RESET tracking + VREG status.
//  - EmbrRp2350Watchdog: virtual-time countdown + TRIGGER + persistent SCRATCH0..7.
//  - EmbrRp2350Spi: ARM PL022 SPI master forwarding to ISPIPeripheral (EmbrSt7789).
//  - EmbrRp2350Uart: ARM PL011 UART with RP2350 4-way atomic aliases.
//  - EmbrRp2350Dma: 16-channel DMA with DMA_IRQ_0.
//  - EmbrRp2350Pwm: 12-slice PWM with 0x800+slice*8+chan*4 compare mirrors.
//  - EmbrRp2350Hazard3Irq: Hazard3 external IRQ array CSRs (0xBE0..0xBE5) + MEIP.

using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.CPU;
using Antmicro.Renode.Peripherals.IRQControllers;
using Antmicro.Renode.Peripherals.Memory;
using Antmicro.Renode.Peripherals.Miscellaneous;
using Antmicro.Renode.Peripherals.SPI;
using Antmicro.Renode.Peripherals.UART;
using Antmicro.Renode.Peripherals.Timers;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public static class Rp2350BusAlias
    {
        public static uint ApplyWrite(uint current, long fullOffset, uint value, out long regOffset)
        {
            long alias = (fullOffset >> 12) & 0x3L;
            regOffset = fullOffset & 0xFFFL;
            switch (alias)
            {
                case 1: return current ^ value;
                case 2: return current | value;
                case 3: return current & ~value;
                default: return value;
            }
        }
    }

    public class EmbrRp2350RegBlock :
        IDoubleWordPeripheral,
        IWordPeripheral,
        IBytePeripheral,
        IKnownSize
    {
        private readonly string kind;
        private readonly Dictionary<long, uint> regs = new Dictionary<long, uint>();
        private readonly object sync = new object();

        private const long PsmForceOff = 0x04;
        private const uint PsmProc1 = 1U << 24;

        public EmbrRp2350RegBlock(string kind = "generic")
        {
            this.kind = kind ?? "generic";
            Reset();
        }

        /// <summary>For the PSM on a machine with both cores: whom to tell that core 1 is held in reset.</summary>
        public EmbrRp2350Sio Cores { get; set; }

        public long Size => 0x4000;

        public void Reset()
        {
            lock (sync)
            {
                regs.Clear();
                if (kind == "resets")
                {
                    regs[0x00] = 0x1FFFFFFF;
                }
                else if (kind == "xosc")
                {
                    regs[0x00] = 0x00000AA0;
                    regs[0x04] = 0x80001000;
                }
                else if (kind == "pll")
                {
                    regs[0x00] = 0x80000001;
                    regs[0x04] = 0x0000002D;
                }
                else if (kind == "clocks")
                {
                    regs[0x30] = 0x00000000;
                    regs[0x3C] = 0x00000000;
                }
                else if (kind == "sysinfo")
                {
                    regs[0x00] = 0x20004027;
                    regs[0x04] = 0x00000000;
                    regs[0x08] = 0x00000000;
                }
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            long regOff = offset & 0xFFFL;
            lock (sync)
            {
                if (kind == "resets" && regOff == 0x08)
                {
                    uint rst = regs.TryGetValue(0x00, out uint r) ? r : 0x1FFFFFFF;
                    return (~rst) & 0x1FFFFFFF;
                }
                if (kind == "xosc" && regOff == 0x04)
                {
                    return 0x80001000;
                }
                if (kind == "pll" && regOff == 0x00)
                {
                    uint cs = regs.TryGetValue(0x00, out uint v) ? v : 1U;
                    return cs | 0x80000000U;
                }
                if (kind == "clocks")
                {
                    if (regOff == 0x38)
                    {
                        uint ctrl = regs.TryGetValue(0x30, out uint c) ? c : 0U;
                        return 1U << (int)(ctrl & 0x3U);
                    }
                    if (regOff == 0x44)
                    {
                        uint ctrl = regs.TryGetValue(0x3C, out uint c) ? c : 0U;
                        return 1U << (int)(ctrl & 0x1U);
                    }
                    if (regOff == 0x98)
                    {
                        return 1U << 4;
                    }
                }
                return regs.TryGetValue(regOff, out uint val) ? val : 0U;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            lock (sync)
            {
                long regOff = offset & 0xFFFL;
                uint cur = regs.TryGetValue(regOff, out uint existing) ? existing : 0U;
                uint next = Rp2350BusAlias.ApplyWrite(cur, offset, value, out _);
                regs[regOff] = next;
                if (Cores != null && regOff == PsmForceOff && ((cur ^ next) & PsmProc1) != 0)
                {
                    Cores.HoldCore1((next & PsmProc1) != 0);
                }
            }
        }

        public ushort ReadWord(long offset)
        {
            uint w = ReadDoubleWord(offset & ~3L);
            return (ushort)((w >> (int)((offset & 2L) * 8)) & 0xFFFFU);
        }

        public void WriteWord(long offset, ushort value)
        {
            uint cur = ReadDoubleWord(offset & ~3L);
            int shift = (int)((offset & 2L) * 8);
            uint mask = 0xFFFFU << shift;
            WriteDoubleWord(offset & ~3L, (cur & ~mask) | ((uint)value << shift));
        }

        public byte ReadByte(long offset)
        {
            uint w = ReadDoubleWord(offset & ~3L);
            return (byte)((w >> (int)((offset & 3L) * 8)) & 0xFFU);
        }

        public void WriteByte(long offset, byte value)
        {
            uint cur = ReadDoubleWord(offset & ~3L);
            int shift = (int)((offset & 3L) * 8);
            uint mask = 0xFFU << shift;
            WriteDoubleWord(offset & ~3L, (cur & ~mask) | ((uint)value << shift));
        }
    }

    public class EmbrRp2350Bootram :
        IDoubleWordPeripheral,
        IWordPeripheral,
        IBytePeripheral,
        IKnownSize
    {
        private readonly IMachine machine;
        private readonly byte[] ram = new byte[0x800];
        private readonly object sync = new object();
        private uint writeOnce0;
        private uint writeOnce1;
        private uint bootlockStat = 0xFFU;
        private bool stubInitialized;

        public EmbrRp2350Bootram(IMachine machine)
        {
            this.machine = machine ?? throw new ArgumentNullException(nameof(machine));
            Reset();
        }

        public long Size => 0x4000;

        public void Reset()
        {
            lock (sync)
            {
                Array.Clear(ram, 0, ram.Length);
                writeOnce0 = 0U;
                writeOnce1 = 0U;
                bootlockStat = 0xFFU;
                stubInitialized = false;
                TryInitStubLocked();
            }
        }

        private void TryInitStubLocked()
        {
            if (stubInitialized)
            {
                return;
            }
            foreach (var c in machine.SystemBus.GetCPUs())
            {
                uint stub = (c is RiscV32) ? 0x00008067U : 0xBF004770U;
                ram[0] = (byte)(stub & 0xFFU);
                ram[1] = (byte)((stub >> 8) & 0xFFU);
                ram[2] = (byte)((stub >> 16) & 0xFFU);
                ram[3] = (byte)((stub >> 24) & 0xFFU);
                stubInitialized = true;
                break;
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            long regOff = offset & 0xFFFL;
            lock (sync)
            {
                if (!stubInitialized)
                {
                    TryInitStubLocked();
                }
                if (regOff < 0x800)
                {
                    return BitConverter.ToUInt32(ram, (int)regOff);
                }
                if (regOff == 0x800) return writeOnce0;
                if (regOff == 0x804) return writeOnce1;
                if (regOff == 0x808) return bootlockStat;
                if (regOff >= 0x80C && regOff <= 0x828)
                {
                    int n = (int)((regOff - 0x80C) >> 2);
                    uint bit = 1U << n;
                    if ((bootlockStat & bit) != 0U)
                    {
                        bootlockStat &= ~bit;
                        return bit;
                    }
                    return 0U;
                }
                return 0U;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            long regOff = offset & 0xFFFL;
            lock (sync)
            {
                if (regOff < 0x800)
                {
                    uint cur = BitConverter.ToUInt32(ram, (int)regOff);
                    uint next = Rp2350BusAlias.ApplyWrite(cur, offset, value, out _);
                    ram[regOff + 0] = (byte)(next & 0xFFU);
                    ram[regOff + 1] = (byte)((next >> 8) & 0xFFU);
                    ram[regOff + 2] = (byte)((next >> 16) & 0xFFU);
                    ram[regOff + 3] = (byte)((next >> 24) & 0xFFU);
                    return;
                }
                if (regOff == 0x800)
                {
                    writeOnce0 |= value;
                    return;
                }
                if (regOff == 0x804)
                {
                    writeOnce1 |= value;
                    return;
                }
                if (regOff >= 0x80C && regOff <= 0x828)
                {
                    int n = (int)((regOff - 0x80C) >> 2);
                    bootlockStat |= 1U << n;
                }
            }
        }

        public ushort ReadWord(long offset)
        {
            uint w = ReadDoubleWord(offset & ~3L);
            return (ushort)((w >> (int)((offset & 2L) * 8)) & 0xFFFFU);
        }

        public void WriteWord(long offset, ushort value)
        {
            uint cur = ReadDoubleWord(offset & ~3L);
            int shift = (int)((offset & 2L) * 8);
            uint mask = 0xFFFFU << shift;
            WriteDoubleWord(offset & ~3L, (cur & ~mask) | ((uint)value << shift));
        }

        public byte ReadByte(long offset)
        {
            uint w = ReadDoubleWord(offset & ~3L);
            return (byte)((w >> (int)((offset & 3L) * 8)) & 0xFFU);
        }

        public void WriteByte(long offset, byte value)
        {
            uint cur = ReadDoubleWord(offset & ~3L);
            int shift = (int)((offset & 3L) * 8);
            uint mask = 0xFFU << shift;
            WriteDoubleWord(offset & ~3L, (cur & ~mask) | ((uint)value << shift));
        }
    }

    public class EmbrRp2350Sio :
        IDoubleWordPeripheral,
        IWordPeripheral,
        IBytePeripheral,
        IKnownSize,
        INumberedGPIOOutput,
        IGPIOReceiver
    {
        private const int PinCount = 30;
        private readonly IMachine machine;
        private readonly object sync = new object();
        private readonly Dictionary<int, IGPIO> connections = new Dictionary<int, IGPIO>();

        private uint gpioOut;
        private uint gpioOe;
        private uint gpioInExternal = 0xFFFFFFFFU;
        private uint levels = 0xFFFFFFFFU;
        private uint spinlocks;
        // A bit for each core.
        private uint riscvSoftIrq;
        // By the core that reads it.
        private const int MailboxDepth = 4;
        private readonly Queue<uint>[] mailbox = { new Queue<uint>(), new Queue<uint>() };
        private readonly uint[] mailboxErrors = new uint[2];
        private readonly uint[] doorbells = new uint[2];
        private readonly uint[] launchWords = new uint[3];
        private int launchStep;
        private bool core1Runs;
        private uint mtimeCtrl = 0x0000000DU;
        // MTIME counts from mtimeAnchorValue at mtimeAnchorSeconds of virtual
        // time, at 1 MHz (the tick generator) or, with MTIME_CTRL.FULLSPEED,
        // at clk_sys; MTIME_CTRL.EN stops it.
        private const double MtimeFullSpeedHz = 150000000.0;
        private const double MtimeTickHz = 1000000.0;
        private ulong mtimeAnchorValue;
        private double mtimeAnchorSeconds;
        // One count for both cores, and by core what it is compared with.
        private readonly ulong[] mtimeCmp = { ulong.MaxValue, ulong.MaxValue };
        // By core, when its MTIMECMP is due: one timer each, set again at each write. A new
        // ScheduleAction at each write would stay in Renode's clock until its time, and FreeRTOS
        // writes MTIMECMP at every tick: thousands of them, which Renode walks at every step.
        private readonly LimitTimer[] mtimeDue = new LimitTimer[2];

        public EmbrRp2350Sio(IMachine machine)
        {
            this.machine = machine ?? throw new ArgumentNullException(nameof(machine));
            for (int i = 0; i < PinCount; i++)
            {
                connections[i] = new GPIO();
            }
            MtimeIrq = new GPIO();
            MtimeIrq1 = new GPIO();
            for (int core = 0; core < 2; core++)
            {
                int which = core;
                mtimeDue[core] = new LimitTimer(machine.ClockSource, 1000000, null, $"rp2350-mtime{core}", 1,
                    Direction.Descending, enabled: false, workMode: WorkMode.OneShot, eventEnabled: true,
                    autoUpdate: true);
                mtimeDue[core].LimitReached += () =>
                {
                    lock (sync)
                    {
                        ScheduleMtime(which);
                    }
                };
            }
            SoftIrq = new GPIO();
            SoftIrq1 = new GPIO();
            FifoIrq = new GPIO();
            FifoIrq1 = new GPIO();
            BellIrq = new GPIO();
            BellIrq1 = new GPIO();
            Reset();
        }

        public IReadOnlyDictionary<int, IGPIO> Connections => connections;

        /// <summary>
        /// The entries in the machine's clock, for the tests: a few for each timer of the twin. An entry
        /// that was set again stays until its time, so a twin that leaks them has thousands.
        /// </summary>
        public int ClockEntries => System.Linq.Enumerable.Count(machine.ClockSource.GetAllClockEntries());

        // Interrupt 29 of each core, and a RISC-V core's own software interrupt.
        public GPIO MtimeIrq { get; }
        public GPIO MtimeIrq1 { get; }
        public GPIO SoftIrq { get; }
        public GPIO SoftIrq1 { get; }

        // Interrupts 25 and 26 of each core.
        public GPIO FifoIrq { get; }
        public GPIO FifoIrq1 { get; }
        public GPIO BellIrq { get; }
        public GPIO BellIrq1 { get; }

        /// <summary>The second core, if the machine has it (renode/boards/rp2350_core1_*.repl).</summary>
        public ICPU Core1 { get; set; }

        /// <summary>Its interrupt controller, which is part of the core and goes into reset with it.</summary>
        public IPeripheral Core1Irq { get; set; }

        public long Size => 0x1000;

        /// <summary>A pin's level has changed, driven by the chip or from outside.</summary>
        public event Action<int, bool> PinChanged;

        public bool GetPin(int pin) => pin >= 0 && pin < PinCount && ((levels >> pin) & 1U) != 0;

        public void ApplyCoprocGpioOut(int op, uint maskOrVal)
        {
            lock (sync)
            {
                switch (op)
                {
                    case 0: gpioOut = maskOrVal; break;
                    case 1: gpioOut ^= maskOrVal; break;
                    case 2: gpioOut |= maskOrVal; break;
                    case 3: gpioOut &= ~maskOrVal; break;
                    case 4: gpioOe = maskOrVal; break;
                    case 5: gpioOe ^= maskOrVal; break;
                    case 6: gpioOe |= maskOrVal; break;
                    case 7: gpioOe &= ~maskOrVal; break;
                }
                UpdateOutputs();
            }
        }

        public void SetPinOutput(int pin, bool level)
        {
            if (pin < 0 || pin >= PinCount) return;
            lock (sync)
            {
                if (level) gpioOut |= (1U << pin); else gpioOut &= ~(1U << pin);
                UpdateOutputs();
            }
        }

        public void SetPinOe(int pin, bool oe)
        {
            if (pin < 0 || pin >= PinCount) return;
            lock (sync)
            {
                if (oe) gpioOe |= (1U << pin); else gpioOe &= ~(1U << pin);
                UpdateOutputs();
            }
        }

        public void Reset()
        {
            lock (sync)
            {
                gpioOut = 0;
                gpioOe = 0;
                spinlocks = 0;
                riscvSoftIrq = 0;
                mtimeCtrl = 0x0000000DU;
                mtimeAnchorValue = 0;
                mtimeAnchorSeconds = NowSeconds();
                for (int core = 0; core < 2; core++)
                {
                    mtimeCmp[core] = ulong.MaxValue;
                    mtimeDue[core].Enabled = false;
                    mailbox[core].Clear();
                    mailboxErrors[core] = 0;
                    doorbells[core] = 0;
                }
                MtimeIrq.Set(false);
                MtimeIrq1.Set(false);
                core1Runs = false;
                launchStep = 0;
                UpdateCoreIrqs();
                UpdateOutputs();
            }
        }

        public void OnGPIO(int number, bool value)
        {
            if (number < 0 || number >= PinCount)
            {
                return;
            }
            lock (sync)
            {
                if (value)
                {
                    gpioInExternal |= 1U << number;
                }
                else
                {
                    gpioInExternal &= ~(1U << number);
                }
                UpdateOutputs();
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            lock (sync)
            {
                if (offset >= 0x100 && offset < 0x180)
                {
                    int idx = (int)((offset - 0x100) >> 2);
                    uint bit = 1U << idx;
                    if ((spinlocks & bit) != 0)
                    {
                        return 0U;
                    }
                    spinlocks |= bit;
                    return bit;
                }

                int me = CurrentCore();
                switch (offset)
                {
                    case 0x000: return (uint)me;
                    case 0x004: return (gpioOut & gpioOe) | (gpioInExternal & ~gpioOe);
                    case 0x008: return 0U;
                    case 0x010: return gpioOut;
                    case 0x030: return gpioOe;
                    case 0x050: // FIFO_ST: VLD, RDY, WOF, ROE
                        return (mailbox[me].Count > 0 ? 1U : 0U) |
                               (mailbox[1 - me].Count < MailboxDepth ? 2U : 0U) | mailboxErrors[me];
                    case 0x058:
                        {
                            if (mailbox[me].Count == 0)
                            {
                                mailboxErrors[me] |= 8U;
                                UpdateCoreIrqs();
                                return 0U;
                            }
                            uint word = mailbox[me].Dequeue();
                            UpdateCoreIrqs();
                            return word;
                        }
                    case 0x05C: return spinlocks;
                    case 0x180: case 0x184: return doorbells[1 - me];
                    case 0x188: case 0x18C: return doorbells[me];
                    case 0x1A0: return riscvSoftIrq | (riscvSoftIrq << 8);
                    case 0x1A4: return mtimeCtrl;
                    case 0x1B0: return (uint)(ReadMtime() & 0xFFFFFFFFUL);
                    case 0x1B4: return (uint)(ReadMtime() >> 32);
                    case 0x1B8: return (uint)(mtimeCmp[me] & 0xFFFFFFFFUL);
                    case 0x1BC: return (uint)(mtimeCmp[me] >> 32);
                    default: return 0U;
                }
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            lock (sync)
            {
                if (offset >= 0x100 && offset < 0x180)
                {
                    int idx = (int)((offset - 0x100) >> 2);
                    spinlocks &= ~(1U << idx);
                    return;
                }

                int me = CurrentCore();
                switch (offset)
                {
                    case 0x050: mailboxErrors[me] &= ~value; UpdateCoreIrqs(); return;
                    case 0x054: Post(me, value); return;
                    case 0x180: doorbells[1 - me] |= value & 0xFFU; UpdateCoreIrqs(); return;
                    case 0x184: doorbells[1 - me] &= ~value; UpdateCoreIrqs(); return;
                    case 0x188: doorbells[me] |= value & 0xFFU; UpdateCoreIrqs(); return;
                    case 0x18C: doorbells[me] &= ~value; UpdateCoreIrqs(); return;
                    case 0x010: gpioOut = value; UpdateOutputs(); return;
                    case 0x018: gpioOut |= value; UpdateOutputs(); return;
                    case 0x020: gpioOut &= ~value; UpdateOutputs(); return;
                    case 0x028: gpioOut ^= value; UpdateOutputs(); return;
                    case 0x030: gpioOe = value; UpdateOutputs(); return;
                    case 0x038: gpioOe |= value; UpdateOutputs(); return;
                    case 0x040: gpioOe &= ~value; UpdateOutputs(); return;
                    case 0x048: gpioOe ^= value; UpdateOutputs(); return;
                    case 0x1A0:
                        // Bits 0 and 1 set the cores' interrupts, 8 and 9 clear them; setting wins.
                        riscvSoftIrq = ((riscvSoftIrq & ~(value >> 8)) | value) & 3U;
                        UpdateCoreIrqs();
                        return;
                    case 0x1A4:
                        ReanchorMtime(ReadMtime());
                        mtimeCtrl = value;
                        ScheduleMtimes();
                        return;
                    case 0x1B0:
                        {
                            ulong cur = ReadMtime();
                            ulong next = (cur & 0xFFFFFFFF00000000UL) | value;
                            ReanchorMtime(next);
                            ScheduleMtimes();
                            return;
                        }
                    case 0x1B4:
                        {
                            ulong cur = ReadMtime();
                            ulong next = (cur & 0x00000000FFFFFFFFUL) | ((ulong)value << 32);
                            ReanchorMtime(next);
                            ScheduleMtimes();
                            return;
                        }
                    case 0x1B8:
                        mtimeCmp[me] = (mtimeCmp[me] & 0xFFFFFFFF00000000UL) | value;
                        ScheduleMtime(me);
                        return;
                    case 0x1BC:
                        mtimeCmp[me] = (mtimeCmp[me] & 0x00000000FFFFFFFFUL) | ((ulong)value << 32);
                        ScheduleMtime(me);
                        return;
                }
            }
        }

        public ushort ReadWord(long offset)
        {
            uint w = ReadDoubleWord(offset & ~3L);
            return (ushort)((w >> (int)((offset & 2L) * 8)) & 0xFFFFU);
        }

        public void WriteWord(long offset, ushort value)
        {
            uint cur = ReadDoubleWord(offset & ~3L);
            int shift = (int)((offset & 2L) * 8);
            uint mask = 0xFFFFU << shift;
            WriteDoubleWord(offset & ~3L, (cur & ~mask) | ((uint)value << shift));
        }

        public byte ReadByte(long offset)
        {
            uint w = ReadDoubleWord(offset & ~3L);
            return (byte)((w >> (int)((offset & 3L) * 8)) & 0xFFU);
        }

        public void WriteByte(long offset, byte value)
        {
            uint cur = ReadDoubleWord(offset & ~3L);
            int shift = (int)((offset & 3L) * 8);
            uint mask = 0xFFU << shift;
            WriteDoubleWord(offset & ~3L, (cur & ~mask) | ((uint)value << shift));
        }

        /// <summary>Whether the program has started the second core.</summary>
        public bool IsCore1Running => core1Runs;

        /// <summary>PSM_FRCE_OFF.PROC1: the second core is held in reset, or let go.</summary>
        public void HoldCore1(bool hold)
        {
            lock (sync)
            {
                if (Core1 == null)
                {
                    return;
                }
                core1Runs = false;
                launchStep = 0;
                mailbox[1].Clear();
                Core1.IsHalted = true;
                UpdateCoreIrqs();
            }
            // A core can't be reset in the middle of what the other one does.
            machine.ScheduleAction(TimeInterval.FromMicroseconds(1), _ =>
            {
                lock (sync)
                {
                    if (hold)
                    {
                        Core1.Reset(); // Or it would still sleep, if it did
                        if (Core1Irq is EmbrRp2350Hazard3Irq hazard3)
                        {
                            hazard3.ResetWithCore();
                        }
                        else
                        {
                            Core1Irq?.Reset();
                        }
                        Core1.IsHalted = true;
                        (Core1 as BaseCPU)?.Resume(); // Which a reset has paused; halted it stays
                    }
                    else
                    {
                        // The boot ROM says that it is ready, and "sev", as the first core may wait.
                        mailbox[0].Enqueue(0U);
                        UpdateCoreIrqs();
                        foreach (var cpu in machine.SystemBus.GetCPUs())
                        {
                            if (cpu != Core1 && cpu is CortexM first)
                            {
                                first.SetEventFlag();
                            }
                        }
                    }
                }
            });
        }

        private int CurrentCore()
        {
            return Core1 != null && machine.SystemBus.TryGetCurrentCPU(out var cpu) && cpu == Core1 ? 1 : 0;
        }

        private void Post(int from, uint value)
        {
            if (from == 0 && Core1 != null && !core1Runs)
            {
                Launch(value);
            }
            else if (mailbox[1 - from].Count >= MailboxDepth)
            {
                mailboxErrors[from] |= 4U;
            }
            else
            {
                mailbox[1 - from].Enqueue(value);
            }
            UpdateCoreIrqs();
        }

        // What the boot ROM does with the second core (RP2350 datasheet 5.3): it repeats each word, and
        // after 0, 0, 1, vector table, stack and entry it goes there.
        private void Launch(uint value)
        {
            mailbox[0].Enqueue(value);
            if (launchStep < 3)
            {
                launchStep = value == (launchStep == 2 ? 1U : 0U) ? launchStep + 1 : value == 0U ? 1 : 0;
                return;
            }
            launchWords[launchStep++ - 3] = value;
            if (launchStep < 6)
            {
                return;
            }
            launchStep = 0;
            core1Runs = true;
            mailbox[1].Clear();
            if (Core1 is CortexM arm)
            {
                arm.VectorTableOffset = launchWords[0];
                arm.SP = RegisterValue.Create(launchWords[1], 32);
                arm.PC = RegisterValue.Create(launchWords[2], 32);
            }
            else if (Core1 is RiscV32 riscv)
            {
                riscv.MTVEC = RegisterValue.Create(launchWords[0], 32);
                riscv.SetRegisterUnsafe(2, RegisterValue.Create(launchWords[1], 32));
                riscv.PC = RegisterValue.Create(launchWords[2], 32);
            }
            Core1.IsHalted = false;
        }

        private void UpdateCoreIrqs()
        {
            FifoIrq.Set(mailbox[0].Count > 0 || mailboxErrors[0] != 0);
            FifoIrq1.Set(mailbox[1].Count > 0 || mailboxErrors[1] != 0);
            BellIrq.Set(doorbells[0] != 0);
            BellIrq1.Set(doorbells[1] != 0);
            SoftIrq.Set((riscvSoftIrq & 1U) != 0);
            SoftIrq1.Set((riscvSoftIrq & 2U) != 0);
        }

        private void UpdateOutputs()
        {
            for (int i = 0; i < PinCount; i++)
            {
                bool level = ((gpioOe & (1U << i)) != 0)
                    ? ((gpioOut & (1U << i)) != 0)
                    : ((gpioInExternal & (1U << i)) != 0);
                connections[i].Set(level);
                if (level != GetPin(i))
                {
                    levels ^= 1U << i;
                    PinChanged?.Invoke(i, level);
                }
            }
        }

        private double NowSeconds() => machine.ElapsedVirtualTime.TimeElapsed.TotalSeconds;

        private double MtimeHz()
        {
            if ((mtimeCtrl & 1U) == 0)
            {
                return 0.0;
            }
            return (mtimeCtrl & 2U) != 0 ? MtimeFullSpeedHz : MtimeTickHz;
        }

        private ulong ReadMtime()
        {
            double elapsed = NowSeconds() - mtimeAnchorSeconds;
            if (elapsed < 0.0)
            {
                elapsed = 0.0;
            }
            return mtimeAnchorValue + (ulong)(elapsed * MtimeHz());
        }

        private void ReanchorMtime(ulong value)
        {
            mtimeAnchorValue = value;
            mtimeAnchorSeconds = NowSeconds();
        }

        private void ScheduleMtimes()
        {
            ScheduleMtime(0);
            ScheduleMtime(1);
        }

        private void ScheduleMtime(int core)
        {
            GPIO irq = core == 0 ? MtimeIrq : MtimeIrq1;
            mtimeDue[core].Enabled = false;
            if ((mtimeCtrl & 1U) == 0)
            {
                irq.Set(false);
                return;
            }
            ulong now = ReadMtime();
            if (now >= mtimeCmp[core])
            {
                irq.Set(true);
                return;
            }
            irq.Set(false);
            double hz = MtimeHz();
            if (hz <= 0.0 || mtimeCmp[core] == ulong.MaxValue)
            {
                return; // Stopped, or never due: a write to MTIME_CTRL or MTIMECMP reschedules.
            }
            ulong delta = (ulong)Math.Ceiling((mtimeCmp[core] - now) * 1000000.0 / hz);
            if (delta < 1UL)
            {
                delta = 1UL;
            }
            if (delta > 10000000UL)
            {
                delta = 10000000UL;
            }
            mtimeDue[core].Limit = delta;
            mtimeDue[core].ResetValue();
            mtimeDue[core].Enabled = true;
        }
    }

    public class EmbrRp2350Timer :
        IDoubleWordPeripheral,
        IKnownSize,
        INumberedGPIOOutput
    {
        private readonly IMachine machine;
        private readonly object sync = new object();
        private readonly Dictionary<int, IGPIO> connections = new Dictionary<int, IGPIO>();
        private readonly uint[] alarms = new uint[4];
        // By alarm, when it is due: one timer each, set again at each write. A new ScheduleAction at
        // each write would stay in Renode's clock until its time, up to 71 minutes when the alarm is past.
        private readonly LimitTimer[] alarmDue = new LimitTimer[4];

        private ulong baseOffsetUs;
        private ulong frozenAt;
        private bool frozen;
        private uint latchedTimeH;
        private uint writeLowStaging;
        private uint armed;
        private uint intr;
        private uint inte;
        private uint intf;

        public EmbrRp2350Timer(IMachine machine)
        {
            this.machine = machine ?? throw new ArgumentNullException(nameof(machine));
            for (int i = 0; i < 4; i++)
            {
                connections[i] = new GPIO();
                int idx = i;
                alarmDue[i] = new LimitTimer(machine.ClockSource, 1000000, null, $"rp2350-alarm{i}", 1,
                    Direction.Descending, enabled: false, workMode: WorkMode.OneShot, eventEnabled: true,
                    autoUpdate: true);
                alarmDue[i].LimitReached += () => AlarmDue(idx);
            }
            Reset();
        }

        public IReadOnlyDictionary<int, IGPIO> Connections => connections;
        public long Size => 0x4000;

        public void Reset()
        {
            lock (sync)
            {
                Array.Clear(alarms, 0, alarms.Length);
                for (int i = 0; i < 4; i++)
                {
                    alarmDue[i].Enabled = false;
                    connections[i].Set(false);
                }
                baseOffsetUs = 0;
                latchedTimeH = 0;
                writeLowStaging = 0;
                armed = 0;
                intr = 0;
                inte = 0;
                intf = 0;
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            long regOff = offset & 0xFFFL;
            lock (sync)
            {
                switch (regOff)
                {
                    case 0x08: return latchedTimeH;
                    case 0x0C:
                        {
                            ulong t = NowUs();
                            latchedTimeH = (uint)(t >> 32);
                            return (uint)(t & 0xFFFFFFFFUL);
                        }
                    case 0x10: return alarms[0];
                    case 0x14: return alarms[1];
                    case 0x18: return alarms[2];
                    case 0x1C: return alarms[3];
                    case 0x20: return armed;
                    case 0x24: return (uint)(NowUs() >> 32);
                    case 0x28: return (uint)(NowUs() & 0xFFFFFFFFUL);
                    case 0x3C: return intr;
                    case 0x40: return inte;
                    case 0x44: return intf;
                    case 0x48: return (intr | intf) & inte;
                    default: return 0U;
                }
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            lock (sync)
            {
                long regOff = offset & 0xFFFL;
                switch (regOff)
                {
                    case 0x00:
                        baseOffsetUs = ((ulong)value << 32) | writeLowStaging;
                        return;
                    case 0x04:
                        writeLowStaging = value;
                        return;
                    case 0x10:
                    case 0x14:
                    case 0x18:
                    case 0x1C:
                        {
                            int idx = (int)((regOff - 0x10) >> 2);
                            alarms[idx] = Rp2350BusAlias.ApplyWrite(alarms[idx], offset, value, out _);
                            armed |= 1U << idx;
                            ScheduleAlarm(idx);
                            return;
                        }
                    case 0x20:
                        armed &= ~value;
                        for (int i = 0; i < 4; i++)
                        {
                            if ((value & (1U << i)) != 0) alarmDue[i].Enabled = false;
                        }
                        return;
                    case 0x3C:
                        intr &= ~value;
                        UpdateIrqs();
                        return;
                    case 0x40:
                        inte = Rp2350BusAlias.ApplyWrite(inte, offset, value, out _);
                        UpdateIrqs();
                        return;
                    case 0x44:
                        intf = Rp2350BusAlias.ApplyWrite(intf, offset, value, out _);
                        UpdateIrqs();
                        return;
                }
            }
        }

        private ulong NowUs() =>
            (frozen ? frozenAt : (ulong)machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds) + baseOffsetUs;

        // The chip is dormant: the count stands still, and no alarm comes.
        public void Freeze()
        {
            lock (sync)
            {
                frozenAt = (ulong)machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds;
                frozen = true;
                for (int i = 0; i < 4; i++) alarmDue[i].Enabled = false;
            }
        }

        public void Thaw()
        {
            lock (sync)
            {
                baseOffsetUs -= (ulong)machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds - frozenAt;
                frozen = false;
                for (int i = 0; i < 4; i++)
                {
                    if ((armed & (1U << i)) != 0) ScheduleAlarm(i);
                }
            }
        }

        private void ScheduleAlarm(int idx)
        {
            uint nowLow = (uint)(NowUs() & 0xFFFFFFFFUL);
            uint delta = alarms[idx] - nowLow;
            if (delta == 0)
            {
                delta = 1;
            }
            alarmDue[idx].Enabled = false;
            alarmDue[idx].Limit = delta;
            alarmDue[idx].ResetValue();
            alarmDue[idx].Enabled = true;
        }

        private void AlarmDue(int idx)
        {
            lock (sync)
            {
                if ((armed & (1U << idx)) == 0)
                {
                    return;
                }
                armed &= ~(1U << idx);
                intr |= 1U << idx;
                UpdateIrqs();
            }
        }

        private void UpdateIrqs()
        {
            uint active = (intr | intf) & inte;
            for (int i = 0; i < 4; i++)
            {
                connections[i].Set((active & (1U << i)) != 0);
            }
        }
    }

    public class EmbrRp2350Powman :
        IDoubleWordPeripheral,
        IKnownSize
    {
        private const uint HadPor = 1U << 16;
        private const uint HadBor = 1U << 17;
        private const uint HadRunLow = 1U << 18;
        private const uint HadWatchdogSwcore = 1U << 24;
        private const uint HadSwcorePowerDown = 1U << 25;

        // The registers of the always-on timer and of the sequencer are models of their own.
        public EmbrRp2350Powman(EmbrRp2350AonTimer aonTimer, EmbrRp2350Sequencer sequencer, EmbrRp2350Sio sio)
        {
            this.aonTimer = aonTimer;
            this.sequencer = sequencer;
            sequencer.GetPin = sio.GetPin;
            sequencer.SetPin = sio.OnGPIO;
            sequencer.PowersUp = () =>
            {
                lock (sync)
                {
                    pendingChipReset = HadSwcorePowerDown;
                }
            };
            sio.PinChanged += sequencer.OnPin;
            IRQ = new GPIO();
            sequencer.SetInterrupt = IRQ.Set;
        }

        private readonly EmbrRp2350AonTimer aonTimer;
        private readonly EmbrRp2350Sequencer sequencer;

        // POWMAN_IRQ_POW
        public GPIO IRQ { get; }

        // How long after the chip is off somebody presses the first wake-up pin; 0: nobody.
        public uint PressUs
        {
            get => sequencer.PressUs;
            set => sequencer.PressUs = value;
        }

        // What the low-power oscillator really runs at. Set it before the start.
        public uint LposcHz
        {
            get => aonTimer.LposcHz;
            set => aonTimer.LposcHz = value;
        }

        private readonly object sync = new object();
        private uint chipReset = HadPor | HadBor;
        private uint pendingChipReset;
        private bool firstResetDone;
        private uint vregCtrl = 0x00008050U;
        private uint vreg = 0x000000B0U;

        public long Size => 0x4000;

        public void SetPendingWatchdogReset()
        {
            lock (sync)
            {
                pendingChipReset = HadWatchdogSwcore;
            }
        }

        public void ClearPendingForSoftwareReset()
        {
            lock (sync)
            {
                pendingChipReset = 0x80000000U;
            }
        }

        public void Reset()
        {
            sequencer.Reset(); // It isn't on the bus, so the machine leaves it out
            lock (sync)
            {
                if (!firstResetDone)
                {
                    firstResetDone = true;
                    if (pendingChipReset != 0)
                    {
                        chipReset = pendingChipReset == 0x80000000U ? 0U : pendingChipReset;
                        pendingChipReset = 0;
                    }
                    return;
                }
                if (pendingChipReset != 0)
                {
                    chipReset = pendingChipReset == 0x80000000U ? 0U : pendingChipReset;
                    pendingChipReset = 0;
                }
                else
                {
                    chipReset = HadPor | HadBor;
                }
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            long regOff = offset & 0xFFFL;
            if (regOff >= EmbrRp2350AonTimer.First && regOff <= EmbrRp2350AonTimer.Control)
            {
                return aonTimer.Read(regOff);
            }
            if (EmbrRp2350Sequencer.Has(regOff))
            {
                return sequencer.Read(regOff);
            }
            lock (sync)
            {
                switch (regOff)
                {
                    case 0x04: return vregCtrl;
                    case 0x08: return 1U << 4;
                    case 0x0C: return vreg;
                    case 0x2C: return chipReset;
                    default: return 0U;
                }
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            long regOff = offset & 0xFFFL;
            if (EmbrRp2350Sequencer.IsScratch(regOff))
            {
                sequencer.Write(regOff, Rp2350BusAlias.ApplyWrite(sequencer.Read(regOff), offset, value, out _), value);
                return;
            }
            bool isTimer = regOff >= EmbrRp2350AonTimer.First && regOff <= EmbrRp2350AonTimer.Control;
            if (isTimer || EmbrRp2350Sequencer.Has(regOff))
            {
                // A write needs the password in its upper half, also through an alias.
                if ((value >> 16) != 0x5AFE)
                {
                    this.Log(LogLevel.Error, "WRONG, a write to 0x{0:X} without the password", regOff);
                    return;
                }
                long alias = (offset >> 12) & 0x3L;
                uint before = (isTimer ? aonTimer.Read(regOff) : sequencer.Read(regOff)) & 0xFFFFU;
                uint low = value & 0xFFFFU;
                uint next = alias == 0 ? low : alias == 1 ? before ^ low : alias == 2 ? before | low : before & ~low;
                if (!isTimer)
                {
                    sequencer.Write(regOff, next, low);
                    return;
                }
                // Writing 1 clears the alarm, whatever the alias; one that is only read back doesn't.
                if (regOff == EmbrRp2350AonTimer.Control)
                {
                    next = (next & ~0x40U) | (low & 0x40U);
                }
                aonTimer.Write(regOff, next);
                return;
            }
            lock (sync)
            {
                switch (regOff)
                {
                    case 0x04:
                        vregCtrl = Rp2350BusAlias.ApplyWrite(vregCtrl, offset, value, out _);
                        return;
                    case 0x0C:
                        vreg = Rp2350BusAlias.ApplyWrite(vreg, offset, value, out _);
                        return;
                    case 0x2C:
                        {
                            long alias = (offset >> 12) & 0x3L;
                            if (alias == 0 && (value & (HadPor | HadBor | HadRunLow | HadWatchdogSwcore)) != 0)
                            {
                                pendingChipReset = value;
                            }
                            else
                            {
                                chipReset = Rp2350BusAlias.ApplyWrite(chipReset, offset, value, out _);
                            }
                            return;
                        }
                }
            }
        }
    }

    public class EmbrRp2350Watchdog :
        IDoubleWordPeripheral,
        IKnownSize
    {
        private const uint CtrlTrigger = 1U << 31;
        private const uint CtrlEnable = 1U << 30;
        private const uint ReasonTimer = 1U << 0;
        private const uint ReasonForce = 1U << 1;

        private readonly IMachine machine;
        private readonly EmbrRp2350Powman powman;
        private readonly object sync = new object();
        private readonly uint[] scratch = new uint[8];

        private uint ctrl = 0x07000000U;
        private uint loadValue;
        private uint reason;
        private uint pendingReason;
        private ulong deadlineUs;
        private ulong leftUs;
        private ulong timerGen;
        private bool timerArmed;

        public EmbrRp2350Watchdog(IMachine machine, EmbrRp2350Powman powman)
        {
            this.machine = machine ?? throw new ArgumentNullException(nameof(machine));
            this.powman = powman;
        }

        public long Size => 0x4000;

        public void Reset()
        {
            lock (sync)
            {
                ctrl = 0x07000000U;
                loadValue = 0;
                timerGen++;
                timerArmed = false;
                deadlineUs = 0;
                reason = pendingReason;
                pendingReason = 0;
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            long regOff = offset & 0xFFFL;
            lock (sync)
            {
                if (regOff >= 0x0C && regOff <= 0x28)
                {
                    return scratch[(regOff - 0x0C) >> 2];
                }
                switch (regOff)
                {
                    case 0x00:
                        {
                            uint rem = 0;
                            if ((ctrl & CtrlEnable) != 0)
                            {
                                ulong now = NowUs();
                                rem = deadlineUs > now ? (uint)Math.Min(0xFFFFFFUL, deadlineUs - now) : 0U;
                            }
                            return (ctrl & ~0xFFFFFFU) | rem;
                        }
                    case 0x08:
                        return reason;
                    default:
                        return 0U;
                }
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            long regOff = offset & 0xFFFL;
            bool requestReset = false;
            lock (sync)
            {
                if (regOff >= 0x0C && regOff <= 0x28)
                {
                    int idx = (int)((regOff - 0x0C) >> 2);
                    scratch[idx] = Rp2350BusAlias.ApplyWrite(scratch[idx], offset, value, out _);
                    return;
                }

                switch (regOff)
                {
                    case 0x00:
                        {
                            uint next = Rp2350BusAlias.ApplyWrite(ctrl, offset, value, out _);
                            bool trigger = (next & CtrlTrigger) != 0;
                            next &= ~CtrlTrigger;
                            bool wasEn = (ctrl & CtrlEnable) != 0;
                            bool nowEn = (next & CtrlEnable) != 0;
                            ctrl = next;
                            if (trigger)
                            {
                                pendingReason = ReasonForce;
                                powman?.ClearPendingForSoftwareReset();
                                timerGen++;
                                timerArmed = false;
                                requestReset = true;
                            }
                            else if (nowEn && !wasEn)
                            {
                                ArmTimer();
                            }
                            else if (!nowEn)
                            {
                                timerGen++;
                                timerArmed = false;
                            }
                            break;
                        }
                    case 0x04:
                        loadValue = value & 0x00FFFFFFU;
                        if ((ctrl & CtrlEnable) != 0)
                        {
                            ArmTimer();
                        }
                        return;
                }
            }

            if (requestReset)
            {
                machine.RequestReset();
            }
        }

        private ulong NowUs() => (ulong)machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds;

        // The chip is dormant, and its reference clock stands still.
        public void Freeze()
        {
            lock (sync)
            {
                ulong now = NowUs();
                leftUs = deadlineUs > now ? deadlineUs - now : 1U;
                timerGen++;
                timerArmed = false;
            }
        }

        public void Thaw()
        {
            lock (sync)
            {
                if ((ctrl & CtrlEnable) == 0)
                {
                    return;
                }
                deadlineUs = NowUs() + leftUs;
                timerArmed = true;
                ScheduleDeadlineCheck(leftUs, ++timerGen);
            }
        }

        private void ArmTimer()
        {
            uint delayUs = loadValue == 0 ? 1U : loadValue;
            deadlineUs = NowUs() + delayUs;
            if (timerArmed)
            {
                return;
            }
            timerGen++;
            timerArmed = true;
            ScheduleDeadlineCheck(delayUs, timerGen);
        }

        private void ScheduleDeadlineCheck(ulong delayUs, ulong gen)
        {
            ulong clamped = delayUs == 0 ? 1UL : delayUs;
            machine.ScheduleAction(TimeInterval.FromMicroseconds(clamped), _ =>
            {
                bool fire = false;
                lock (sync)
                {
                    if (gen != timerGen || (ctrl & CtrlEnable) == 0)
                    {
                        if (gen == timerGen)
                        {
                            timerArmed = false;
                        }
                        return;
                    }
                    ulong now = NowUs();
                    if (now < deadlineUs)
                    {
                        ScheduleDeadlineCheck(deadlineUs - now, gen);
                        return;
                    }
                    timerArmed = false;
                    pendingReason = ReasonTimer;
                    powman?.SetPendingWatchdogReset();
                    fire = true;
                }
                if (fire)
                {
                    this.Log(LogLevel.Info, "Watchdog timeout reset");
                    machine.RequestReset();
                }
            });
        }
    }

    public class EmbrRp2350Spi :
        NullRegistrationPointPeripheralContainer<ISPIPeripheral>,
        IDoubleWordPeripheral,
        IWordPeripheral,
        IBytePeripheral,
        IKnownSize
    {
        // RP2350 datasheet s12.3 (PL022 SSP): 8-entry RX FIFO, SSPSR status bits.
        private const int RxFifoDepth = 8;
        private readonly Queue<byte> rxFifo = new Queue<byte>();
        private uint cr0;
        private uint cr1;
        private uint cpsr;
        private uint imsc;
        private uint ris;
        private uint dmacr;
        private bool dmaBusy;
        private uint modesSeenMask;
        private long totalBytes;

        public EmbrRp2350Spi(IMachine machine) : base(machine)
        {
            IRQ = new GPIO();
        }

        public GPIO IRQ { get; }
        public long Size => 0x4000;

        public uint GetModesSeenMask() => modesSeenMask;
        public long GetTotalBytes() => totalBytes;

        public ulong ClockHz
        {
            get
            {
                var div = Math.Max(2U, cpsr & 0xFEU);
                var scr = ((cr0 >> 8) & 0xFFU) + 1U;
                return Math.Max(1000UL, 150000000UL / ((ulong)div * scr));
            }
        }

        public void SetDmaBusy(bool busy) => dmaBusy = busy;

        public byte TransferByte(byte tx)
        {
            var mode = (((cr0 & (1U << 6)) != 0U) ? 2U : 0U) | (((cr0 & (1U << 7)) != 0U) ? 1U : 0U);
            var bit = 1U << (int)mode;
            if ((modesSeenMask & bit) == 0U)
            {
                modesSeenMask |= bit;
                this.Log(LogLevel.Info, "spi: mode {0}", mode);
            }
            totalBytes++;
            if ((cr1 & 1U) != 0U) // LBM: internal loopback mode
            {
                return tx;
            }
            return RegisteredPeripheral != null ? RegisteredPeripheral.Transmit(tx) : (byte)0xFF;
        }

        public override void Reset()
        {
            cr0 = 0;
            cr1 = 0;
            cpsr = 0;
            imsc = 0;
            ris = 0;
            dmacr = 0;
            dmaBusy = false;
            modesSeenMask = 0;
            totalBytes = 0;
            rxFifo.Clear();
            IRQ.Set(false);
        }

        public uint ReadDoubleWord(long offset)
        {
            long regOff = offset & 0xFFFL;
            switch (regOff)
            {
                case 0x00: return cr0;
                case 0x04: return cr1;
                case 0x08: return rxFifo.Count > 0 ? rxFifo.Dequeue() : 0U;
                case 0x0C:
                {
                    uint sr = 0x03U; // TFE | TNF
                    if (rxFifo.Count > 0) sr |= 1U << 2; // RNE
                    if (rxFifo.Count >= RxFifoDepth) sr |= 1U << 3; // RFF
                    if (dmaBusy) sr |= 1U << 4; // BSY
                    return sr;
                }
                case 0x10: return cpsr;
                case 0x14: return imsc;
                case 0x18: return ris;
                case 0x1C: return ris & imsc;
                case 0x24: return dmacr;
                default: return 0U;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            long regOff = offset & 0xFFFL;
            switch (regOff)
            {
                case 0x00: cr0 = Rp2350BusAlias.ApplyWrite(cr0, offset, value, out _); return;
                case 0x04: cr1 = Rp2350BusAlias.ApplyWrite(cr1, offset, value, out _); return;
                case 0x08:
                {
                    if ((cr1 & (1U << 1)) == 0U)
                    {
                        this.Log(LogLevel.Error, "Write to SSPDR while SSE=0 ignored (RP2350 s12.3.8)");
                        return;
                    }
                    var rx = TransferByte((byte)(value & 0xFFU));
                    if (rxFifo.Count >= RxFifoDepth)
                    {
                        ris |= 1U; // RORRIS
                    }
                    else
                    {
                        rxFifo.Enqueue(rx);
                    }
                    return;
                }
                case 0x10: cpsr = Rp2350BusAlias.ApplyWrite(cpsr, offset, value, out _); return;
                case 0x14: imsc = Rp2350BusAlias.ApplyWrite(imsc, offset, value, out _); return;
                case 0x20: ris &= ~(value & 0x3U); return; // SSPICR
                case 0x24: dmacr = Rp2350BusAlias.ApplyWrite(dmacr, offset, value, out _); return;
            }
        }

        public ushort ReadWord(long offset) => (ushort)ReadDoubleWord(offset);
        public void WriteWord(long offset, ushort value) => WriteDoubleWord(offset, value);
        public byte ReadByte(long offset) => (byte)ReadDoubleWord(offset);
        public void WriteByte(long offset, byte value) => WriteDoubleWord(offset, value);
    }

    // A PL011 (RP2350 datasheet 12.1). Its transmit interrupt comes when the FIFO drains
    // to its level, not while it is empty: enabled before the first byte, nothing happens.
    public class EmbrRp2350Uart : EmbrUartLine, IDoubleWordPeripheral, IWordPeripheral, IBytePeripheral, IKnownSize
    {
        public EmbrRp2350Uart(IMachine machine, EmbrRp2350Dma dma = null, int txDreq = -1, int rxDreq = -1,
            uint clkPeriHz = 150000000U) : base(machine)
        {
            this.dma = dma;
            this.txDreq = txDreq;
            this.rxDreq = rxDreq;
            this.clkPeriHz = clkPeriHz;
            IRQ = new GPIO();
            if (dma != null)
            {
                if (rxDreq >= 0) dma.AddRequest((uint)rxDreq, () => (dmacr & 1U) != 0U && RxCount > 0);
                if (txDreq >= 0) dma.AddRequest((uint)txDreq, () => (dmacr & 2U) != 0U && TxCount < TxDepth);
            }
            Reset();
        }

        public GPIO IRQ { get; }
        public long Size => 0x4000;

        public override uint BaudRate
        {
            get
            {
                double div = ibrd + (fbrd / 64.0);
                return div == 0.0 ? 115200U : (uint)Math.Round(clkPeriHz / (16.0 * div));
            }
        }

        public override void Reset()
        {
            base.Reset();
            lock (Sync)
            {
                ibrd = 0;
                fbrd = 0;
                lcrH = 0;
                cr = 0x0300U;
                ifls = 0x12U;
                imsc = 0;
                ris = 0;
                dmacr = 0;
                IRQ.Set(false);
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            lock (Sync)
            {
                switch (offset & 0xFFFL)
                {
                    case 0x00:
                        uint value = Take();
                        if (RxCount < RxLevel)
                        {
                            ris &= ~RxInterrupt;
                        }
                        if (RxCount == 0)
                        {
                            ris &= ~TimeoutInterrupt;
                            StopQuiet();
                        }
                        UpdateIrq();
                        return value;
                    case 0x18: // FR: TXFE, RXFF, TXFF, RXFE, BUSY
                        return (TxCount == 0 ? 1U << 7 : 0U) | (RxCount >= RxDepth ? 1U << 6 : 0U)
                            | (TxCount >= TxDepth ? 1U << 5 : 0U) | (RxCount == 0 ? 1U << 4 : 0U)
                            | (TxIdle ? 0U : 1U << 3);
                    case 0x24: return ibrd;
                    case 0x28: return fbrd;
                    case 0x2C: return lcrH;
                    case 0x30: return cr;
                    case 0x34: return ifls;
                    case 0x38: return imsc;
                    case 0x3C: return ris;
                    case 0x40: return ris & imsc;
                    case 0x48: return dmacr;
                    default: return 0U;
                }
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            lock (Sync)
            {
                switch (offset & 0xFFFL)
                {
                    case 0x00:
                        var before = TxCount;
                        Send((byte)value);
                        if (TxCount > TxLevel)
                        {
                            ris &= ~TxInterrupt;
                        }
                        else if (before == 0 && TxCount == 0)
                        {
                            ris |= TxInterrupt; // Straight on to the wire: there is room again
                        }
                        break;
                    case 0x24: ibrd = Rp2350BusAlias.ApplyWrite(ibrd, offset, value, out _); break;
                    case 0x28: fbrd = Rp2350BusAlias.ApplyWrite(fbrd, offset, value, out _); break;
                    case 0x2C: lcrH = Rp2350BusAlias.ApplyWrite(lcrH, offset, value, out _); break;
                    case 0x30: cr = Rp2350BusAlias.ApplyWrite(cr, offset, value, out _); break;
                    case 0x34: ifls = Rp2350BusAlias.ApplyWrite(ifls, offset, value, out _); break;
                    case 0x38: imsc = Rp2350BusAlias.ApplyWrite(imsc, offset, value, out _); break;
                    case 0x44: ris &= ~value; break;
                    case 0x48:
                        dmacr = Rp2350BusAlias.ApplyWrite(dmacr, offset, value, out _);
                        ServiceDma();
                        break;
                }
                UpdateIrq();
            }
        }

        public ushort ReadWord(long offset) => (ushort)ReadDoubleWord(offset);
        public void WriteWord(long offset, ushort value) => WriteDoubleWord(offset, value);
        public byte ReadByte(long offset) => (byte)ReadDoubleWord(offset);
        public void WriteByte(long offset, byte value) => WriteDoubleWord(offset, value);

        protected override int RxDepth => HasFifo ? 32 : 1;
        protected override int TxDepth => HasFifo ? 32 : 1;
        protected override int QuietBits => 32;

        protected override void ByteCame(bool kept)
        {
            if (!kept)
            {
                ris |= OverrunInterrupt;
            }
            if (RxCount >= RxLevel)
            {
                ris |= RxInterrupt;
            }
            ServiceDma();
            UpdateIrq();
        }

        protected override void ByteWent()
        {
            if (TxCount == TxLevel)
            {
                ris |= TxInterrupt;
            }
            ServiceDma();
            UpdateIrq();
        }

        protected override void WentQuiet()
        {
            if (RxCount > 0)
            {
                ris |= TimeoutInterrupt;
                UpdateIrq();
            }
        }

        private void ServiceDma()
        {
            if ((dmacr & 1U) != 0U && RxCount > 0)
            {
                dma?.Service((uint)rxDreq);
            }
            if ((dmacr & 2U) != 0U && dma != null)
            {
                Fill(() => dma.Service((uint)txDreq));
            }
        }

        private void UpdateIrq() => IRQ.Set((ris & imsc) != 0);

        private bool HasFifo => (lcrH & (1U << 4)) != 0U;
        // IFLS: an eighth, a quarter, a half, three quarters or seven eighths of 32.
        private int RxLevel => HasFifo ? Levels[Math.Min(4U, (ifls >> 3) & 7U)] : 1;
        private int TxLevel => HasFifo ? Levels[Math.Min(4U, ifls & 7U)] : 0;

        private static readonly int[] Levels = { 4, 8, 16, 24, 28 };
        private const uint RxInterrupt = 1U << 4, TxInterrupt = 1U << 5, TimeoutInterrupt = 1U << 6;
        private const uint OverrunInterrupt = 1U << 10;

        private readonly EmbrRp2350Dma dma;
        private readonly int txDreq;
        private readonly int rxDreq;
        private readonly uint clkPeriHz;
        private uint ibrd;
        private uint fbrd;
        private uint lcrH;
        private uint cr;
        private uint ifls;
        private uint imsc;
        private uint ris;
        private uint dmacr;
    }

    public class EmbrRp2350Dma :
        IDoubleWordPeripheral,
        IKnownSize,
        INumberedGPIOOutput
    {
        private const int ChannelCount = 16;
        private const uint DreqForce = 63;
        private const uint DreqSpi0Tx = 24;
        private const uint DreqSpi0Rx = 25;
        private const uint DreqSpi1Tx = 26;
        private const uint DreqSpi1Rx = 27;
        private const uint CtrlBusyBit = 1U << 26;
        private const ulong SliceUs = 100;
        private const uint CountMask = 0x0FFFFFFF;
        private const uint CountEndless = 0xF; // TRANS_COUNT.MODE

        private readonly IMachine machine;
        private readonly object sync = new object();
        private readonly Dictionary<int, IGPIO> connections = new Dictionary<int, IGPIO>();
        private readonly uint[] readAddr = new uint[ChannelCount];
        private readonly uint[] writeAddr = new uint[ChannelCount];
        private readonly uint[] transCount = new uint[ChannelCount];
        private readonly uint[] ctrl = new uint[ChannelCount];
        private readonly bool[] busy = new bool[ChannelCount];
        private readonly LimitTimer paceTimer;
        private uint intr;
        private uint inte0;
        private uint ints0;
        private uint inte1;
        private uint ints1;
        // Peripherals that say themselves when they have or want an item.
        private readonly Dictionary<uint, Func<bool>> requests = new Dictionary<uint, Func<bool>>();

        public EmbrRp2350Dma(IMachine machine)
        {
            this.machine = machine ?? throw new ArgumentNullException(nameof(machine));
            for (int i = 0; i < 4; i++)
            {
                connections[i] = new GPIO();
            }
            paceTimer = new LimitTimer(machine.ClockSource, 1000000, this, "rp2350-dma", SliceUs,
                Direction.Ascending, false, WorkMode.Periodic, true);
            paceTimer.LimitReached += OnPaceTick;
            Reset();
        }

        public IReadOnlyDictionary<int, IGPIO> Connections => connections;
        public long Size => 0x4000;

        public void Reset()
        {
            lock (sync)
            {
                paceTimer.Enabled = false;
                Array.Clear(readAddr, 0, ChannelCount);
                Array.Clear(writeAddr, 0, ChannelCount);
                Array.Clear(transCount, 0, ChannelCount);
                Array.Clear(ctrl, 0, ChannelCount);
                Array.Clear(busy, 0, ChannelCount);
                intr = 0;
                inte0 = 0;
                ints0 = 0;
                inte1 = 0;
                ints1 = 0;
                for (int i = 0; i < 4; i++) connections[i].Set(false);
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            long regOff = offset & 0xFFFL;
            lock (sync)
            {
                if (regOff < ChannelCount * 0x40)
                {
                    int ch = (int)(regOff >> 6);
                    int sub = (int)(regOff & 0x3F);
                    switch (sub)
                    {
                        case 0x00: case 0x14: case 0x28: case 0x3C: return readAddr[ch];
                        case 0x04: case 0x18: case 0x2C: case 0x34: return writeAddr[ch];
                        case 0x08: case 0x1C: case 0x24: case 0x38: return transCount[ch];
                        case 0x0C: case 0x10: case 0x20: case 0x30:
                            return (ctrl[ch] & ~CtrlBusyBit) | (busy[ch] ? CtrlBusyBit : 0U);
                    }
                }
                switch (regOff)
                {
                    case 0x400: return intr;
                    case 0x404: return inte0;
                    case 0x40C: return ints0;
                    case 0x414: return inte1;
                    case 0x41C: return ints1;
                    case 0x464: return 0U; // CHAN_ABORT clears once abort finishes
                }
                return 0U;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            lock (sync)
            {
                long regOff = offset & 0xFFFL;
                if (regOff < ChannelCount * 0x40)
                {
                    int ch = (int)(regOff >> 6);
                    int sub = (int)(regOff & 0x3F);
                    bool trigger = false;
                    switch (sub)
                    {
                        case 0x00: readAddr[ch] = value; break;
                        case 0x04: writeAddr[ch] = value; break;
                        case 0x08: transCount[ch] = value; break;
                        case 0x0C: ctrl[ch] = value; trigger = true; break;
                        case 0x10: ctrl[ch] = value; break;
                        case 0x14: readAddr[ch] = value; break;
                        case 0x18: writeAddr[ch] = value; break;
                        case 0x1C: transCount[ch] = value; trigger = true; break;
                        case 0x20: ctrl[ch] = value; break;
                        case 0x24: transCount[ch] = value; break;
                        case 0x28: readAddr[ch] = value; break;
                        case 0x2C: writeAddr[ch] = value; trigger = true; break;
                        case 0x30: ctrl[ch] = value; break;
                        case 0x34: writeAddr[ch] = value; break;
                        case 0x38: transCount[ch] = value; break;
                        case 0x3C: readAddr[ch] = value; trigger = true; break;
                    }
                    if (trigger && (ctrl[ch] & 1U) != 0)
                    {
                        TriggerChannel(ch);
                    }
                    return;
                }

                switch (regOff)
                {
                    case 0x400:
                    case 0x40C:
                    case 0x41C:
                        intr &= ~value;
                        UpdateIrqs();
                        return;
                    case 0x404:
                        inte0 = Rp2350BusAlias.ApplyWrite(inte0, offset, value, out _);
                        UpdateIrqs();
                        return;
                    case 0x414:
                        inte1 = Rp2350BusAlias.ApplyWrite(inte1, offset, value, out _);
                        UpdateIrqs();
                        return;
                    case 0x450: // MULTI_CHAN_TRIGGER (RP2350 s12.6.10)
                        for (int ch = 0; ch < ChannelCount; ch++)
                        {
                            if ((value & (1U << ch)) != 0U && (ctrl[ch] & 1U) != 0U)
                            {
                                TriggerChannel(ch);
                            }
                        }
                        return;
                    case 0x464: // CHAN_ABORT (RP2350 s12.6.10)
                        for (int ch = 0; ch < ChannelCount; ch++)
                        {
                            if ((value & (1U << ch)) != 0U)
                            {
                                busy[ch] = false;
                            }
                        }
                        UpdateSpiBusyAndTimer();
                        return;
                }
            }
        }

        private static uint TreqOf(uint ctrlVal) => (ctrlVal >> 17) & 0x3FU;

        private static bool IsSpiDreq(uint dreq) =>
            dreq == DreqSpi0Tx || dreq == DreqSpi0Rx || dreq == DreqSpi1Tx || dreq == DreqSpi1Rx;

        private EmbrRp2350Spi FindSpi(int unit)
        {
            ulong addr = (unit == 0) ? 0x40080000UL : 0x40088000UL;
            return machine.SystemBus.WhatPeripheralIsAt(addr) as EmbrRp2350Spi;
        }

        private void TriggerChannel(int ch)
        {
            uint dreq = TreqOf(ctrl[ch]);
            if (IsSpiDreq(dreq))
            {
                if ((transCount[ch] & 0x0FFFFFFFU) == 0U)
                {
                    FinishChannel(ch);
                    return;
                }
                busy[ch] = true;
                UpdateSpiBusyAndTimer();
                return;
            }
            busy[ch] = true;
            if (dreq != DreqForce && !requests.ContainsKey(dreq))
            {
                this.Log(LogLevel.Error, "channel {0} waits for request {1}, which nothing here makes", ch, dreq);
                return;
            }
            if (dreq != DreqForce)
            {
                // Not before the program that starts it goes on.
                machine.ScheduleAction(TimeInterval.FromMicroseconds(1), _ => Service(dreq));
                return;
            }
            Step(ch);
        }

        // The peripheral with request @p dreq: @p isReady says whether it has, or takes, an
        // item now. It calls Service() when that becomes true.
        public void AddRequest(uint dreq, Func<bool> isReady)
        {
            lock (sync)
            {
                requests[dreq] = isReady;
            }
        }

        public void Service(uint dreq)
        {
            lock (sync)
            {
                for (int ch = 0; ch < ChannelCount; ch++)
                {
                    if (busy[ch] && TreqOf(ctrl[ch]) == dreq)
                    {
                        Step(ch);
                    }
                }
            }
        }

        private void UpdateSpiBusyAndTimer()
        {
            bool anyActive = false;
            bool spi0Active = false;
            bool spi1Active = false;
            ulong minTotalUs = SliceUs;

            for (int ch = 0; ch < ChannelCount; ch++)
            {
                if (!busy[ch]) continue;
                uint dreq = TreqOf(ctrl[ch]);
                if (dreq == DreqSpi0Tx)
                {
                    anyActive = true;
                    spi0Active = true;
                    var spi = FindSpi(0);
                    ulong clk = spi != null ? spi.ClockHz : 1000000UL;
                    ulong us = ((ulong)(transCount[ch] & 0x0FFFFFFFU) * 8UL * 1000000UL + clk - 1UL) / clk;
                    if (us < minTotalUs) minTotalUs = Math.Max(1UL, us);
                }
                else if (dreq == DreqSpi1Tx)
                {
                    anyActive = true;
                    spi1Active = true;
                    var spi = FindSpi(1);
                    ulong clk = spi != null ? spi.ClockHz : 1000000UL;
                    ulong us = ((ulong)(transCount[ch] & 0x0FFFFFFFU) * 8UL * 1000000UL + clk - 1UL) / clk;
                    if (us < minTotalUs) minTotalUs = Math.Max(1UL, us);
                }
            }

            FindSpi(0)?.SetDmaBusy(spi0Active);
            FindSpi(1)?.SetDmaBusy(spi1Active);

            if (anyActive)
            {
                if (!paceTimer.Enabled || minTotalUs < paceTimer.Limit)
                {
                    paceTimer.Limit = Math.Max(1UL, minTotalUs);
                    paceTimer.Value = 0;
                    paceTimer.Enabled = true;
                }
            }
            else
            {
                paceTimer.Enabled = false;
            }
        }

        private void OnPaceTick()
        {
            lock (sync)
            {
                StepSpiUnit(0, DreqSpi0Tx, DreqSpi0Rx);
                StepSpiUnit(1, DreqSpi1Tx, DreqSpi1Rx);
                UpdateSpiBusyAndTimer();
            }
        }

        private void StepSpiUnit(int unit, uint txDreq, uint rxDreq)
        {
            int txCh = -1;
            int rxCh = -1;
            for (int ch = 0; ch < ChannelCount; ch++)
            {
                if (!busy[ch]) continue;
                uint d = TreqOf(ctrl[ch]);
                if (d == txDreq) txCh = ch;
                else if (d == rxDreq) rxCh = ch;
            }
            if (txCh < 0) return;

            var spi = FindSpi(unit);
            ulong clk = spi != null ? spi.ClockHz : 1000000UL;
            uint bytesPerSlice = (uint)Math.Max(1UL, (clk * paceTimer.Limit) / (8UL * 1000000UL));
            uint rem = transCount[txCh] & 0x0FFFFFFFU;
            uint n = Math.Min(rem, bytesPerSlice);

            bool txIncr = (ctrl[txCh] & (1U << 4)) != 0U;
            bool rxIncr = (rxCh >= 0) && ((ctrl[rxCh] & (1U << 6)) != 0U);
            uint r = readAddr[txCh];
            uint w = (rxCh >= 0) ? writeAddr[rxCh] : 0U;

            for (uint i = 0; i < n; i++)
            {
                byte txByte = machine.SystemBus.ReadByte(r);
                if (txIncr) r++;
                byte rxByte = spi != null ? spi.TransferByte(txByte) : (byte)0xFF;
                if (rxCh >= 0 && (transCount[rxCh] & 0x0FFFFFFFU) > 0U)
                {
                    machine.SystemBus.WriteByte(w, rxByte);
                    if (rxIncr) w++;
                    transCount[rxCh]--;
                }
                transCount[txCh]--;
            }
            readAddr[txCh] = r;
            if (rxCh >= 0) writeAddr[rxCh] = w;

            if ((transCount[txCh] & 0x0FFFFFFFU) == 0U)
            {
                FinishChannel(txCh);
            }
            if (rxCh >= 0 && (transCount[rxCh] & 0x0FFFFFFFU) == 0U)
            {
                FinishChannel(rxCh);
            }
        }

        private void FinishChannel(int ch)
        {
            busy[ch] = false;
            bool irqQuiet = (ctrl[ch] & (1U << 23)) != 0U;
            if (!irqQuiet)
            {
                intr |= 1U << ch;
            }
            UpdateIrqs();
        }

        private void UpdateIrqs()
        {
            ints0 = intr & inte0;
            ints1 = intr & inte1;
            connections[0].Set(ints0 != 0);
            connections[1].Set(ints1 != 0);
        }

        // Moves items for as long as the peripheral is ready; all of them if there is none.
        private void Step(int ch)
        {
            uint c = ctrl[ch];
            int dataSize = 1 << (int)((c >> 2) & 0x3U);
            if (dataSize > 4) dataSize = 1;
            uint ringBits = (c >> 8) & 0xFU;
            bool ringOnWrite = (c & (1U << 12)) != 0U;
            requests.TryGetValue(TreqOf(c), out var isReady);
            while (busy[ch] && (transCount[ch] & CountMask) > 0U && (isReady == null || isReady()))
            {
                if (dataSize == 1)
                {
                    machine.SystemBus.WriteByte(writeAddr[ch], machine.SystemBus.ReadByte(readAddr[ch]));
                }
                else if (dataSize == 2)
                {
                    machine.SystemBus.WriteWord(writeAddr[ch], machine.SystemBus.ReadWord(readAddr[ch]));
                }
                else
                {
                    machine.SystemBus.WriteDoubleWord(writeAddr[ch], machine.SystemBus.ReadDoubleWord(readAddr[ch]));
                }
                if ((c & (1U << 4)) != 0U)
                {
                    readAddr[ch] = Advance(readAddr[ch], dataSize, ringOnWrite ? 0U : ringBits);
                }
                if ((c & (1U << 6)) != 0U)
                {
                    writeAddr[ch] = Advance(writeAddr[ch], dataSize, ringOnWrite ? ringBits : 0U);
                }
                if ((transCount[ch] >> 28) != CountEndless)
                {
                    transCount[ch]--;
                }
            }
            if (busy[ch] && (transCount[ch] & CountMask) == 0U)
            {
                FinishChannel(ch);
            }
        }

        // The next address; with a ring, its lowest @p ringBits bits wrap.
        private static uint Advance(uint address, int bytes, uint ringBits)
        {
            uint next = address + (uint)bytes;
            uint mask = (1U << (int)ringBits) - 1U;
            return ringBits == 0U ? next : (address & ~mask) | (next & mask);
        }
    }

    public class EmbrRp2350Pwm :
        IDoubleWordPeripheral,
        IWordPeripheral,
        IKnownSize
    {
        private const int SliceCount = 12;
        private readonly uint[,] regs = new uint[SliceCount, 5];
        private readonly object sync = new object();

        public long Size => 0x4000;

        public void Reset()
        {
            lock (sync)
            {
                Array.Clear(regs, 0, regs.Length);
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            long regOff = offset & 0xFFFL;
            lock (sync)
            {
                if (regOff < SliceCount * 20)
                {
                    int slice = (int)(regOff / 20);
                    int field = (int)((regOff % 20) >> 2);
                    return regs[slice, field];
                }
                if (regOff >= 0x800 && regOff < 0x800 + SliceCount * 8)
                {
                    int idx = (int)((regOff - 0x800) >> 2);
                    int slice = idx >> 1;
                    int chan = idx & 1;
                    uint cc = regs[slice, 3];
                    return chan == 0 ? (cc & 0xFFFFU) : ((cc >> 16) & 0xFFFFU);
                }
                return 0U;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            long regOff = offset & 0xFFFL;
            lock (sync)
            {
                if (regOff < SliceCount * 20)
                {
                    int slice = (int)(regOff / 20);
                    int field = (int)((regOff % 20) >> 2);
                    regs[slice, field] = Rp2350BusAlias.ApplyWrite(regs[slice, field], offset, value, out _);
                }
            }
        }

        public ushort ReadWord(long offset)
        {
            uint w = ReadDoubleWord(offset & ~3L);
            return (ushort)((w >> (int)((offset & 2L) * 8)) & 0xFFFFU);
        }

        public void WriteWord(long offset, ushort value)
        {
            uint cur = ReadDoubleWord(offset & ~3L);
            int shift = (int)((offset & 2L) * 8);
            uint mask = 0xFFFFU << shift;
            WriteDoubleWord(offset & ~3L, (cur & ~mask) | ((uint)value << shift));
        }
    }

    public class EmbrRp2350Hazard3Irq :
        IDoubleWordPeripheral,
        IKnownSize,
        IIRQController,
        IGPIOReceiver
    {
        private const int IrqCount = 52;
        private readonly IMachine machine;
        private readonly RiscV32 cpu;
        private readonly ulong romMretAddress;
        private readonly object sync = new object();

        private readonly ulong[] meiea = new ulong[4];
        private readonly ushort[] meifa = new ushort[4];
        private readonly ushort[] meipa = new ushort[4];
        private readonly ushort[] meipra = new ushort[16];
        private uint meicontext = 0x00008000U;
        private uint pmpcfgm0;
        private uint msleep;

        private bool pendingReturn;
        private ulong returnPc;
        private ulong savedMtvec;

        public EmbrRp2350Hazard3Irq(IMachine machine, RiscV32 cpu, ulong romMretAddress = 0x000000F0)
        {
            this.machine = machine ?? throw new ArgumentNullException(nameof(machine));
            this.cpu = cpu ?? throw new ArgumentNullException(nameof(cpu));
            this.romMretAddress = romMretAddress;
            this.cpu.AddHookAtInterruptBegin(OnInterruptBegin);
            this.cpu.AddHook(romMretAddress, OnMretStub);
            // Xh3bextm h3.bextmi (custom-0, funct3 100), which pico-sdk's
            // Hazard3 soft-float emits: rd = (rs1 >> shamt) & ((1 << n) - 1),
            // with n - 1 in bits 28:26 and shamt in bits 24:20.
            this.cpu.InstallCustomInstruction(
                "000xxx0xxxxxxxxxx100xxxxx0001011", ExecuteBextmi, "h3.bextmi");
            EmbrHazard3Zcmp.Install(machine, cpu);
            this.cpu.RegisterCSR(0xBD0, () => { lock (sync) { return pmpcfgm0; } },
                v => { lock (sync) { pmpcfgm0 = (uint)v & 0xFFFFU; } }, "pmpcfgm0");
            this.cpu.RegisterCSR(0xBF0, () => { lock (sync) { return msleep; } },
                v => { lock (sync) { msleep = (uint)v & 0x7U; } }, "msleep");
            this.cpu.RegisterCSR(0xBE4, ReadMeinext, WriteMeinext, "meinext");
            this.cpu.RegisterCSR(0xBE5, ReadMeicontext, WriteMeicontext, "meicontext");
        }

        private ulong ReadMeinext()
        {
            lock (sync)
            {
                return ComputeMeinextLocked(out _);
            }
        }

        private void WriteMeinext(ulong wval)
        {
            lock (sync)
            {
                if ((wval & 1UL) != 0)
                {
                    ComputeMeinextLocked(out int bestIrq);
                    if (bestIrq >= 0)
                    {
                        meifa[bestIrq >> 4] &= (ushort)~(1U << (bestIrq & 15));
                        uint prio = GetPriority(bestIrq);
                        uint curPreempt = (meicontext >> 16) & 0x1FU;
                        uint curPPreempt = (meicontext >> 24) & 0xFU;
                        uint newPreempt = Math.Min(16U, prio + 1U);
                        meicontext = (meicontext & ~0xFF1F9FF0U)
                            | ((curPPreempt & 0xFU) << 28)
                            | ((curPreempt & 0xFU) << 24)
                            | (newPreempt << 16)
                            | (((uint)bestIrq & 0x1FFU) << 4);
                    }
                    else
                    {
                        meicontext |= 0x00008000U;
                    }
                    EvaluateMeipLocked();
                }
            }
        }

        private ulong ReadMeicontext()
        {
            lock (sync)
            {
                uint mieVal = (uint)cpu.MIE.RawValue;
                uint saves = ((mieVal & 0x80U) != 0 ? 8U : 0U) | ((mieVal & 0x8U) != 0 ? 4U : 0U);
                return (meicontext & ~0x0CU) | saves;
            }
        }

        private void WriteMeicontext(ulong wval)
        {
            lock (sync)
            {
                uint v = (uint)wval;
                if ((v & 2U) != 0)
                {
                    uint mieVal = (uint)cpu.MIE.RawValue;
                    cpu.MIE = RegisterValue.Create(mieVal & ~0x88UL, 32);
                    meicontext = v & 0xFF1F9FF1U;
                }
                else
                {
                    meicontext = v & 0xFF1F9FF1U;
                    uint restoreMie = 0;
                    if ((v & 8U) != 0) restoreMie |= 0x80U;
                    if ((v & 4U) != 0) restoreMie |= 0x8U;
                    if (restoreMie != 0)
                    {
                        cpu.MIE = RegisterValue.Create(cpu.MIE.RawValue | restoreMie, 32);
                    }
                }
                EvaluateMeipLocked();
            }
        }

        public long Size => 4;

        public uint ReadDoubleWord(long offset) => 0U;

        public void WriteDoubleWord(long offset, uint value) { }

        public void Reset()
        {
            lock (sync)
            {
                Array.Clear(meipa, 0, meipa.Length);
                ResetWithCore();
            }
        }

        /// <summary>The core alone is reset: what peripherals ask for stays.</summary>
        public void ResetWithCore()
        {
            lock (sync)
            {
                Array.Clear(meiea, 0, meiea.Length);
                Array.Clear(meifa, 0, meifa.Length);
                Array.Clear(meipra, 0, meipra.Length);
                meicontext = 0x00008000U;
                pmpcfgm0 = 0;
                msleep = 0;
                pendingReturn = false;
                cpu.OnGPIO(11, false);
            }
        }

        public void OnGPIO(int number, bool value)
        {
            if (number < 0 || number >= IrqCount)
            {
                return;
            }
            lock (sync)
            {
                int w = number >> 4;
                ushort bit = (ushort)(1U << (number & 15));
                if (value)
                {
                    meipa[w] |= bit;
                }
                else
                {
                    meipa[w] &= (ushort)~bit;
                }
                EvaluateMeipLocked();
            }
        }

        // Hazard3's IRQ-array CSRs index a window with the written value, so
        // tlib's read-modify-write CSR callbacks can't express them: the hart
        // raises an illegal-instruction trap, which is emulated here. A hook
        // added while the hart is already trapping only takes effect from the
        // next translation block, so the trap is not caught at its vector:
        // at interrupt begin (PC still the CSR instruction) the CSR access is
        // emulated and MTVEC is pointed at the ROM's `mret` stub, whose hook
        // (installed up front) steps MEPC past the instruction and restores
        // MTVEC before the `mret` returns.
        private void OnInterruptBegin(ulong idx)
        {
            if (idx != 2)
            {
                return;
            }
            ulong pc = cpu.PC.RawValue;
            uint insn = machine.SystemBus.ReadDoubleWord(pc);
            if ((insn & 0x7FU) != 0x73U)
            {
                return;
            }
            uint funct3 = (insn >> 12) & 0x7U;
            if (funct3 == 0 || funct3 == 4)
            {
                return;
            }
            uint csr = (insn >> 20) & 0xFFFU;
            if (!IsHazard3Csr(csr))
            {
                return;
            }

            int rd = (int)((insn >> 7) & 0x1FU);
            int rs1 = (int)((insn >> 15) & 0x1FU);
            uint wval = (funct3 & 0x4U) != 0
                ? (uint)rs1
                : (rs1 == 0 ? 0U : (uint)cpu.GetRegister(rs1).RawValue);

            uint rval;
            lock (sync)
            {
                rval = ExecuteHazard3Csr(csr, funct3 & 0x3U, rd != 0, wval, rs1 != 0);
                EvaluateMeipLocked();
                pendingReturn = true;
                returnPc = pc + 4;
                savedMtvec = cpu.MTVEC.RawValue;
            }
            if (rd != 0)
            {
                cpu.SetRegister(rd, RegisterValue.Create(rval, 32));
            }
            cpu.MTVEC = RegisterValue.Create(romMretAddress, 32);
        }

        private void ExecuteBextmi(ulong insn)
        {
            int rd = (int)((insn >> 7) & 0x1FUL);
            int rs1 = (int)((insn >> 15) & 0x1FUL);
            int shamt = (int)((insn >> 20) & 0x1FUL);
            int nbits = (int)((insn >> 26) & 0x7UL) + 1;
            uint src = rs1 == 0 ? 0U : (uint)cpu.GetRegister(rs1).RawValue;
            uint val = (src >> shamt) & ((1U << nbits) - 1U);
            if (rd != 0)
            {
                cpu.SetRegister(rd, RegisterValue.Create(val, 32));
            }
        }

        private void OnMretStub(ICPU c, ulong addr)
        {
            ulong ret;
            ulong mtvec;
            lock (sync)
            {
                if (!pendingReturn)
                {
                    return;
                }
                pendingReturn = false;
                ret = returnPc;
                mtvec = savedMtvec;
            }
            cpu.MTVEC = RegisterValue.Create(mtvec, 32);
            cpu.MEPC = RegisterValue.Create(ret, 32);
        }

        private static bool IsHazard3Csr(uint csr)
        {
            return csr == 0xBD0U || (csr >= 0xBE0U && csr <= 0xBE5U) || csr == 0xBF0U;
        }

        private uint ExecuteHazard3Csr(uint csr, uint op, bool hasRead, uint wval, bool doWrite)
        {
            switch (csr)
            {
                case 0xBD0U:
                    return RwSimple(ref pmpcfgm0, op, wval, doWrite, 0xFFFFU);
                case 0xBF0U:
                    return RwSimple(ref msleep, op, wval, doWrite, 0x7U);
                case 0xBE0U:
                    return AccessArray(meiea, op, wval, doWrite);
                case 0xBE1U:
                    {
                        int idx = (int)(wval & 0x1FU);
                        ushort val = idx < 4 ? (ushort)(meipa[idx] | meifa[idx]) : (ushort)0;
                        return (uint)val << 16;
                    }
                case 0xBE2U:
                    {
                        int idx = (int)(wval & 0x1FU);
                        ushort cur = idx < 4 ? meifa[idx] : (ushort)0;
                        ushort mask = (ushort)(wval >> 16);
                        if (idx < 4 && (doWrite || op == 1))
                        {
                            if (op == 1) meifa[idx] = mask;
                            else if (op == 2) meifa[idx] = (ushort)(cur | mask);
                            else if (op == 3) meifa[idx] = (ushort)(cur & ~mask);
                        }
                        return (uint)cur << 16;
                    }
                case 0xBE3U:
                    {
                        int idx = (int)(wval & 0x1FU);
                        ushort cur = idx < meipra.Length ? meipra[idx] : (ushort)0;
                        ushort mask = (ushort)(wval >> 16);
                        if (idx < meipra.Length && (doWrite || op == 1))
                        {
                            if (op == 1) meipra[idx] = mask;
                            else if (op == 2) meipra[idx] = (ushort)(cur | mask);
                            else if (op == 3) meipra[idx] = (ushort)(cur & ~mask);
                        }
                        return (uint)cur << 16;
                    }
                case 0xBE4U:
                    {
                        uint nextVal = ComputeMeinextLocked(out int bestIrq);
                        if (bestIrq >= 0)
                        {
                            meifa[bestIrq >> 4] &= (ushort)~(1U << (bestIrq & 15));
                        }
                        if ((op == 1 || (op == 2 && doWrite)) && (wval & 1U) != 0)
                        {
                            if (bestIrq >= 0)
                            {
                                uint prio = GetPriority(bestIrq);
                                uint curPreempt = (meicontext >> 16) & 0x1FU;
                                uint curPPreempt = (meicontext >> 24) & 0xFU;
                                uint newPreempt = Math.Min(16U, prio + 1U);
                                meicontext = (meicontext & ~0xFF1F9FF0U)
                                    | ((curPPreempt & 0xFU) << 28)
                                    | ((curPreempt & 0xFU) << 24)
                                    | (newPreempt << 16)
                                    | (((uint)bestIrq & 0x1FFU) << 4);
                            }
                            else
                            {
                                meicontext |= 0x00008000U;
                            }
                        }
                        _ = hasRead;
                        return nextVal;
                    }
                case 0xBE5U:
                    {
                        uint cur = meicontext & ~0x0CU;
                        uint mieVal = (uint)cpu.MIE.RawValue;
                        if ((op == 1 || (op == 2 && doWrite)) && (wval & 2U) != 0)
                        {
                            uint saves = ((mieVal & 0x80U) != 0 ? 8U : 0U) | ((mieVal & 0x8U) != 0 ? 4U : 0U);
                            cur |= saves;
                            cpu.MIE = RegisterValue.Create(mieVal & ~0x88UL, 32);
                        }
                        if (op == 1)
                        {
                            meicontext = wval & 0xFF1F9FF1U;
                            uint restoreMie = 0;
                            if ((wval & 8U) != 0) restoreMie |= 0x80U;
                            if ((wval & 4U) != 0) restoreMie |= 0x8U;
                            if (restoreMie != 0)
                            {
                                cpu.MIE = RegisterValue.Create(cpu.MIE.RawValue | restoreMie, 32);
                            }
                        }
                        else if (op == 2 && doWrite)
                        {
                            meicontext |= (wval & 0xFF1F9FF1U);
                        }
                        else if (op == 3 && doWrite)
                        {
                            meicontext &= ~(wval & 0xFF1F9FF1U);
                        }
                        return cur;
                    }
                default:
                    return 0U;
            }
        }

        private static uint RwSimple(ref uint reg, uint op, uint wval, bool doWrite, uint mask)
        {
            uint cur = reg;
            if (op == 1) reg = wval & mask;
            else if (op == 2 && doWrite) reg = (cur | wval) & mask;
            else if (op == 3 && doWrite) reg = (cur & ~wval) & mask;
            return cur;
        }

        private static uint AccessArray(ulong[] arr, uint op, uint wval, bool doWrite)
        {
            int idx = (int)(wval & 0x1FU);
            uint cur = idx < arr.Length ? (uint)arr[idx] : 0U;
            uint mask = (wval >> 16) & 0xFFFFU;
            if (idx < arr.Length && (doWrite || op == 1))
            {
                if (op == 1) arr[idx] = mask;
                else if (op == 2) arr[idx] = cur | mask;
                else if (op == 3) arr[idx] = cur & ~mask;
            }
            return cur << 16;
        }

        private uint GetPriority(int irq)
        {
            int w = irq >> 2;
            int shift = (irq & 3) * 4;
            return w < meipra.Length ? (uint)((meipra[w] >> shift) & 0xFU) : 0U;
        }

        private uint ComputeMeinextLocked(out int bestIrq)
        {
            uint ppreempt = (meicontext >> 24) & 0xFU;
            bestIrq = -1;
            int bestPrio = -1;
            for (int irq = 0; irq < IrqCount; irq++)
            {
                int w = irq >> 4;
                ushort bit = (ushort)(1U << (irq & 15));
                bool active = ((meipa[w] | meifa[w]) & (ushort)meiea[w] & bit) != 0;
                if (!active) continue;
                int prio = (int)GetPriority(irq);
                if (prio < (int)ppreempt) continue;
                if (prio > bestPrio)
                {
                    bestPrio = prio;
                    bestIrq = irq;
                }
            }
            return bestIrq >= 0 ? (uint)(bestIrq << 2) : 0x80000000U;
        }

        private void EvaluateMeipLocked()
        {
            uint preempt = (meicontext >> 16) & 0x1FU;
            bool any = false;
            for (int irq = 0; irq < IrqCount; irq++)
            {
                int w = irq >> 4;
                ushort bit = (ushort)(1U << (irq & 15));
                if (((meipa[w] | meifa[w]) & (ushort)meiea[w] & bit) != 0)
                {
                    if (GetPriority(irq) >= preempt)
                    {
                        any = true;
                        break;
                    }
                }
            }
            cpu.OnGPIO(11, any);
        }
    }
}

namespace Antmicro.Renode.Peripherals.MTD
{
    public class EmbrRp2350Flash :
        IDoubleWordPeripheral,
        IWordPeripheral,
        IBytePeripheral,
        IKnownSize
    {
        public const uint FlashBase = 0x10000000U;
        public const int FlashSize = 4 * 1024 * 1024;
        public const int SectorSize = 4096;
        public const int PageSize = 256;
        public const uint SramStart = 0x20000000U;
        public const uint SramEnd = 0x20082000U;

        private const uint RomRetStub = 0x000000F0U;
        private const uint RomLookupAddr = 0x00000100U;
        private const uint RomFuncBase = 0x00000110U;
        private const uint RomDevInfoData = 0x00000200U;
        private const uint RomDevInfoPtr = 0x00000204U;
        private const uint RomSavedXipPtr = 0x00000208U;
        private const uint RomPartTablePtr = 0x0000020CU;
        private const uint RomPartTableData = 0x00000210U;
        private const uint RomRiscvEntry = 0x00007DFCU;

        private const uint CodeBootromStateReset = ('S') | ('R' << 8);
        private const uint CodeConnectInternalFlash = ('I') | ('F' << 8);
        private const uint CodeFlashExitXip = ('E') | ('X' << 8);
        private const uint CodeFlashRangeErase = ('R') | ('E' << 8);
        private const uint CodeFlashRangeProgram = ('R') | ('P' << 8);
        private const uint CodeFlashFlushCache = ('F') | ('C' << 8);
        private const uint CodeFlashEnterCmdXip = ('C') | ('X' << 8);
        private const uint CodeGetSysInfo = ('G') | ('S' << 8);
        private const uint CodeResetAddrTrans = ('R') | ('A' << 8);
        private const uint CodeSelectXipReadMode = ('X') | ('M' << 8);
        private const uint CodeReboot = ('R') | ('B' << 8);
        private const uint CodeFlashDevinfoPtr = ('F') | ('D' << 8);
        private const uint CodeSavedXipPtr = ('X') | ('F' << 8);
        private const uint CodePartTablePtr = ('P') | ('T' << 8);

        private static readonly byte[] DefaultUniqueId = new byte[]
        {
            0x50, 0x32, 0x52, 0x45, 0x4E, 0x4F, 0x23, 0x50
        };

        private readonly IMachine machine;
        private readonly MappedMemory flash;
        private readonly MappedMemory rom;
        // The core whose hook runs. The two take turns on one thread, so there is one at a time.
        private ICPU cpu;
        // The one that the boot ROM starts the program on.
        private readonly ICPU core0;
        private ICPU core1;
        private readonly EmbrRp2350Sio sio;
        private readonly object sync = new object();

        private uint directCsr = 0x01800000U;
        private uint m0Timing = 0x00000004U;
        private uint m0Rfmt;
        private uint m0Rcmd;
        private uint m1Timing = 0x00000004U;
        private uint m1Rfmt;
        private uint m1Rcmd;
        private uint m1Wfmt;
        private uint m1Wcmd;
        private readonly Queue<byte> directRx = new Queue<byte>();
        private int spiByteIndex;
        private byte spiCmd;
        private long resetOnProgramOffset = -1;

        // tlib's Cortex-M register index of the current-security PSP.
        private const int ArmPspCurrRegister = 108;
        // By core: the fault handler hooked until it begins. A hook that stays would fire in code that the
        // next program has at that address (the bootloader's handler is in the app's __udivmoddi4), and each
        // hit makes Renode take its breakpoint out and put it back.
        private readonly HashSet<(CortexM, ulong)> hookedArmFaults = new HashSet<(CortexM, ulong)>();
        // By core: the instruction that has faulted, until the fault handler begins.
        private readonly Dictionary<ICPU, (ulong Pc, uint Hw0, uint Hw1)> armFaults =
            new Dictionary<ICPU, (ulong, uint, uint)>();

        public EmbrRp2350Flash(
            IMachine machine,
            MappedMemory flash,
            MappedMemory rom,
            ICPU cpu,
            EmbrRp2350Sio sio = null)
        {
            this.machine = machine ?? throw new ArgumentNullException(nameof(machine));
            this.flash = flash ?? throw new ArgumentNullException(nameof(flash));
            this.rom = rom ?? throw new ArgumentNullException(nameof(rom));
            this.cpu = cpu ?? throw new ArgumentNullException(nameof(cpu));
            core0 = cpu;
            this.sio = sio;

            FillFlashErased();
            PopulateBootRom();
            InstallCpuHooks(cpu);
        }

        /// <summary>The second core calls the same boot ROM, and traps the same instructions.</summary>
        public ICPU Core1
        {
            set
            {
                core1 = value;
                InstallCpuHooks(value);
            }
        }

        /// <summary>
        /// Fault handlers still hooked, for the tests: 0 whenever no coprocessor trap is under way.
        /// </summary>
        public int FaultHandlerHooks
        {
            get
            {
                lock (sync)
                {
                    return hookedArmFaults.Count;
                }
            }
        }

        /// <summary>
        /// Arms a one-shot machine reset when ProgramRange writes @p address
        /// (a flash offset in [0, FlashSize) or its XIP address in
        /// [FlashBase, FlashBase + FlashSize)). Off until armed.
        /// </summary>
        public void ResetOnProgram(long address)
        {
            long off = (address >= FlashBase && address < FlashBase + FlashSize)
                ? (address - FlashBase)
                : address;
            lock (sync)
            {
                resetOnProgramOffset = off;
            }
        }

        /// <summary>Disarms any armed ResetOnProgram hook.</summary>
        public void ClearResetOnProgram()
        {
            lock (sync)
            {
                resetOnProgramOffset = -1;
            }
        }

        public long Size => 0x4000;

        public void Reset()
        {
            lock (sync)
            {
                directCsr = 0x01800000U;
                m0Timing = 0x00000004U;
                m0Rfmt = 0;
                m0Rcmd = 0;
                m1Timing = 0x00000004U;
                m1Rfmt = 0;
                m1Rcmd = 0;
                m1Wfmt = 0;
                m1Wcmd = 0;
                directRx.Clear();
                spiByteIndex = 0;
                spiCmd = 0;
                armFaults.Clear();
                foreach (var (arm, addr) in hookedArmFaults)
                {
                    arm.RemoveHook(addr, OnArmCoprocTrap);
                }
                hookedArmFaults.Clear();
            }
            if (core0 is RiscV32 rv)
            {
                rv.PC = RegisterValue.Create(RomRiscvEntry, 32);
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            long regOff = offset & 0xFFFL;
            lock (sync)
            {
                switch (regOff)
                {
                    case 0x00:
                        {
                            uint flags = directCsr & ~0x001F7C02U;
                            flags |= 1U << 11;
                            if (directRx.Count == 0)
                            {
                                flags |= 1U << 16;
                            }
                            else
                            {
                                uint lvl = (uint)Math.Min(7, directRx.Count);
                                flags |= lvl << 18;
                            }
                            return flags;
                        }
                    case 0x08:
                        return directRx.Count > 0 ? directRx.Dequeue() : 0U;
                    case 0x0C: return m0Timing;
                    case 0x10: return m0Rfmt;
                    case 0x14: return m0Rcmd;
                    case 0x20: return m1Timing;
                    case 0x24: return m1Rfmt;
                    case 0x28: return m1Rcmd;
                    case 0x2C: return m1Wfmt;
                    case 0x30: return m1Wcmd;
                    default: return 0U;
                }
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            long regOff = offset & 0xFFFL;
            lock (sync)
            {
                switch (regOff)
                {
                    case 0x00:
                        {
                            uint prev = directCsr;
                            uint next = ApplyAlias(prev, offset, value);
                            directCsr = next;
                            bool wasActive = (prev & 0x1U) != 0 && ((prev & 0x4U) != 0 || (prev & 0x40U) != 0);
                            bool nowActive = (next & 0x1U) != 0 && ((next & 0x4U) != 0 || (next & 0x40U) != 0);
                            if (!nowActive || ((prev & 0x4U) != 0 && (next & 0x4U) == 0))
                            {
                                spiByteIndex = 0;
                                spiCmd = 0;
                            }
                            if ((next & 0x1U) == 0 && wasActive)
                            {
                                directRx.Clear();
                            }
                            return;
                        }
                    case 0x04:
                        HandleDirectTx((byte)(value & 0xFFU));
                        return;
                    case 0x0C: m0Timing = ApplyAlias(m0Timing, offset, value); return;
                    case 0x10: m0Rfmt = ApplyAlias(m0Rfmt, offset, value); return;
                    case 0x14: m0Rcmd = ApplyAlias(m0Rcmd, offset, value); return;
                    case 0x20: m1Timing = ApplyAlias(m1Timing, offset, value); return;
                    case 0x24: m1Rfmt = ApplyAlias(m1Rfmt, offset, value); return;
                    case 0x28: m1Rcmd = ApplyAlias(m1Rcmd, offset, value); return;
                    case 0x2C: m1Wfmt = ApplyAlias(m1Wfmt, offset, value); return;
                    case 0x30: m1Wcmd = ApplyAlias(m1Wcmd, offset, value); return;
                }
            }
        }

        public ushort ReadWord(long offset)
        {
            uint w = ReadDoubleWord(offset & ~3L);
            return (ushort)((w >> (int)((offset & 2L) * 8)) & 0xFFFFU);
        }

        public void WriteWord(long offset, ushort value)
        {
            WriteDoubleWord(offset & ~3L, value);
        }

        public byte ReadByte(long offset)
        {
            uint w = ReadDoubleWord(offset & ~3L);
            return (byte)((w >> (int)((offset & 3L) * 8)) & 0xFFU);
        }

        public void WriteByte(long offset, byte value)
        {
            WriteDoubleWord(offset & ~3L, value);
        }

        private static uint ApplyAlias(uint current, long offset, uint value)
        {
            long alias = (offset >> 12) & 0x3L;
            switch (alias)
            {
                case 1: return current ^ value;
                case 2: return current | value;
                case 3: return current & ~value;
                default: return value;
            }
        }

        private void HandleDirectTx(byte txByte)
        {
            if (spiByteIndex == 0)
            {
                spiCmd = txByte;
                directRx.Enqueue(0x00);
            }
            else if (spiCmd == 0x35)
            {
                directRx.Enqueue(0x02);
            }
            else if (spiCmd == 0x05)
            {
                directRx.Enqueue(0x00);
            }
            else if (spiCmd == 0x4B)
            {
                if (spiByteIndex >= 5 && spiByteIndex < 13)
                {
                    directRx.Enqueue(DefaultUniqueId[spiByteIndex - 5]);
                }
                else
                {
                    directRx.Enqueue(0x00);
                }
            }
            else
            {
                directRx.Enqueue(0x00);
            }
            spiByteIndex++;
        }

        private void FillFlashErased()
        {
            byte[] ones = new byte[4096];
            for (int i = 0; i < ones.Length; i++)
            {
                ones[i] = 0xFF;
            }
            for (int off = 0; off < FlashSize; off += ones.Length)
            {
                flash.WriteBytes(off, ones);
            }
        }

        private void PopulateBootRom()
        {
            rom.WriteDoubleWord(0x0010, 0x01754D75U);
            rom.WriteWord(RomDevInfoData, 0x0900);
            rom.WriteDoubleWord(RomDevInfoPtr, RomDevInfoData);
            rom.WriteDoubleWord(RomSavedXipPtr, 0x400E0001U);
            rom.WriteDoubleWord(RomPartTablePtr, RomPartTableData);
            rom.WriteDoubleWord(RomPartTableData, 0x00010000U);

            if (cpu is CortexM)
            {
                rom.WriteDoubleWord(0x0000, 0x20082000U);
                rom.WriteDoubleWord(0x0004, 0x00000081U);
                rom.WriteWord(0x0014, 0x0000);
                rom.WriteWord(0x0016, (ushort)(RomLookupAddr | 1U));

                rom.WriteWord(0x0080, 0x4803);
                rom.WriteWord(0x0082, 0x4904);
                rom.WriteWord(0x0084, 0x6008);
                rom.WriteWord(0x0086, 0xC806);
                rom.WriteWord(0x0088, 0xF381);
                rom.WriteWord(0x008A, 0x8808);
                rom.WriteWord(0x008C, 0x4710);
                rom.WriteWord(0x008E, 0xBF00);
                rom.WriteDoubleWord(0x0090, FlashBase);
                rom.WriteDoubleWord(0x0094, 0xE000ED08U);

                rom.WriteWord(RomRetStub, 0x4770);
                rom.WriteWord(RomLookupAddr, 0x4770);
                for (uint i = 0; i < 12; i++)
                {
                    rom.WriteWord(RomFuncBase + i * 4U, 0x4770);
                }
            }
            else if (cpu is RiscV32)
            {
                rom.WriteWord(0x7DF8, (ushort)RomLookupAddr);
                rom.WriteWord(0x7DFA, (ushort)RomLookupAddr);
                rom.WriteDoubleWord(RomRiscvEntry, 0x00050067U);
                rom.WriteDoubleWord(RomRetStub, 0x30200073U);
                rom.WriteDoubleWord(RomLookupAddr, 0x00008067U);
                for (uint i = 0; i < 12; i++)
                {
                    rom.WriteDoubleWord(RomFuncBase + i * 4U, 0x00008067U);
                }
            }
        }

        private void InstallCpuHooks(ICPU core)
        {
            if (core is CortexM arm)
            {
                arm.AddHook(RomLookupAddr, OnRomLookup);
                for (uint i = 0; i < 11; i++)
                {
                    uint idx = i;
                    arm.AddHook(RomFuncBase + idx * 4U, (c, addr) => { cpu = c; OnRomFunc(idx); });
                }
                arm.AddHookAtInterruptBegin(idx => { cpu = arm; OnArmInterruptBegin(idx); });
            }
            else if (core is RiscV32 rv)
            {
                rv.AddHook(RomRiscvEntry, OnRiscvBootEntry);
                rv.AddHook(RomLookupAddr, OnRomLookup);
                for (uint i = 0; i < 11; i++)
                {
                    uint idx = i;
                    rv.AddHook(RomFuncBase + idx * 4U, (c, addr) => { cpu = c; OnRomFunc(idx); });
                }
            }
        }

        private void OnRiscvBootEntry(ICPU c, ulong addr)
        {
            uint entry = FlashBase;
            uint sp = 0x20082000U;
            for (uint off = 0; off + 8U <= 512U; off += 4U)
            {
                if (flash.ReadDoubleWord(off) == 0xFFFFDED3U)
                {
                    uint pos = off + 4U;
                    while (pos + 4U < 512U)
                    {
                        uint hdr = flash.ReadDoubleWord(pos);
                        uint itemType = hdr & 0xFFU;
                        uint words = (hdr >> 8) & 0xFFU;
                        if (itemType == 0xFFU || words == 0U || (pos + words * 4U) > 512U)
                        {
                            break;
                        }
                        if (itemType == 0x44U && words >= 2U)
                        {
                            uint cand = flash.ReadDoubleWord(pos + 4U);
                            if (cand >= FlashBase && cand < FlashBase + FlashSize)
                            {
                                entry = cand;
                            }
                            if (words >= 3U)
                            {
                                uint candSp = flash.ReadDoubleWord(pos + 8U);
                                if (candSp >= SramStart && candSp <= SramEnd)
                                {
                                    sp = candSp;
                                }
                            }
                            break;
                        }
                        pos += words * 4U;
                    }
                    break;
                }
            }

            var rv = (RiscV32)c;
            rv.SetRegisterUnsafe(2, RegisterValue.Create(sp, 32));
            rv.SetRegisterUnsafe(10, RegisterValue.Create(entry, 32));
        }

        private void OnRomLookup(ICPU c, ulong addr)
        {
            cpu = c;
            uint code = ReadArg(0) & 0xFFFFU;
            uint mask = ReadArg(1);
            uint res = 0;
            bool isData = (mask & 0x0040U) != 0;
            bool isThumb = cpu is CortexM;

            if (isData)
            {
                switch (code)
                {
                    case CodeFlashDevinfoPtr: res = RomDevInfoPtr; break;
                    case CodeSavedXipPtr: res = RomSavedXipPtr; break;
                    case CodePartTablePtr: res = RomPartTablePtr; break;
                }
            }
            else
            {
                uint fnIdx = uint.MaxValue;
                switch (code)
                {
                    case CodeBootromStateReset: fnIdx = 0; break;
                    case CodeConnectInternalFlash: fnIdx = 1; break;
                    case CodeFlashExitXip: fnIdx = 2; break;
                    case CodeFlashRangeErase: fnIdx = 3; break;
                    case CodeFlashRangeProgram: fnIdx = 4; break;
                    case CodeFlashFlushCache: fnIdx = 5; break;
                    case CodeFlashEnterCmdXip: fnIdx = 6; break;
                    case CodeGetSysInfo: fnIdx = 7; break;
                    case CodeResetAddrTrans: fnIdx = 8; break;
                    case CodeSelectXipReadMode: fnIdx = 9; break;
                    case CodeReboot: fnIdx = 10; break;
                }
                if (fnIdx != uint.MaxValue)
                {
                    res = (RomFuncBase + fnIdx * 4U) | (isThumb ? 1U : 0U);
                }
            }
            WriteRet(res);
        }

        private void OnRomFunc(uint idx)
        {
            switch (idx)
            {
                case 0:
                case 1:
                case 2:
                case 5:
                case 6:
                case 8:
                case 9:
                    return;

                case 3:
                    {
                        uint caller = ReadCallerLinkAddress();
                        if (!IsInSram(caller))
                        {
                            this.Log(LogLevel.Error,
                                "RP2350 flash erase called from XIP/non-SRAM caller=0x{0:X8} (must run from SRAM)",
                                caller);
                            return;
                        }
                        if (IsOtherCoreInFlash("erase"))
                        {
                            return;
                        }
                        EraseRange(ReadArg(0), ReadArg(1));
                        return;
                    }

                case 4:
                    {
                        uint caller = ReadCallerLinkAddress();
                        if (!IsInSram(caller))
                        {
                            this.Log(LogLevel.Error,
                                "RP2350 flash program called from XIP/non-SRAM caller=0x{0:X8} (must run from SRAM)",
                                caller);
                            return;
                        }
                        if (IsOtherCoreInFlash("program"))
                        {
                            return;
                        }
                        ProgramRange(ReadArg(0), ReadArg(1), ReadArg(2));
                        return;
                    }

                case 7:
                    {
                        uint written = HandleGetSysInfo(ReadArg(0), ReadArg(1), ReadArg(2));
                        WriteRet(written);
                        return;
                    }

                case 10:
                    machine.RequestReset();
                    return;
            }
        }

        /// <summary>
        /// On the chip, a core that fetches from the flash meanwhile reads garbage, and crashes
        /// sooner or later. Here nothing is written, so that it shows at once.
        /// </summary>
        private bool IsOtherCoreInFlash(string what)
        {
            if (core1 == null || sio == null || !sio.IsCore1Running)
            {
                return false;
            }
            ICPU other = cpu == core0 ? core1 : core0;
            ulong pc = other.PC.RawValue;
            if (pc < FlashBase || pc >= FlashBase + FlashSize)
            {
                return false;
            }
            this.Log(LogLevel.Error, "RP2350 flash {0} while the other core runs from the flash at 0x{1:X8}", what, pc);
            return true;
        }

        private void EraseRange(uint flashOff, uint count)
        {
            if ((flashOff & (SectorSize - 1U)) != 0 || (count & (SectorSize - 1U)) != 0 ||
                flashOff >= FlashSize || count > (FlashSize - flashOff))
            {
                this.Log(LogLevel.Warning, "Invalid RP2350 flash erase range off=0x{0:X8} len=0x{1:X8}",
                    flashOff, count);
                return;
            }
            byte[] ones = new byte[SectorSize];
            for (int i = 0; i < SectorSize; i++) ones[i] = 0xFF;

            lock (sync)
            {
                for (uint off = flashOff; off < flashOff + count; off += SectorSize)
                {
                    flash.WriteBytes(off, ones);
                    uint sector = off / SectorSize;
                    this.Log(LogLevel.Info, "Erased sector {0}", sector);
                }
            }
        }

        private void ProgramRange(uint flashOff, uint dataPtr, uint count)
        {
            if ((flashOff & (PageSize - 1U)) != 0 || (count & (PageSize - 1U)) != 0 ||
                flashOff >= FlashSize || count > (FlashSize - flashOff))
            {
                this.Log(LogLevel.Warning, "Invalid RP2350 flash program range off=0x{0:X8} len=0x{1:X8}",
                    flashOff, count);
                return;
            }

            bool triggerReset = false;
            long triggerOff = -1;
            lock (sync)
            {
                for (uint i = 0; i < count; i++)
                {
                    byte src = machine.SystemBus.ReadByte(dataPtr + i);
                    byte cur = flash.ReadByte(flashOff + i);
                    flash.WriteByte(flashOff + i, (byte)(cur & src));
                }
                if (resetOnProgramOffset >= 0 &&
                    resetOnProgramOffset >= flashOff &&
                    resetOnProgramOffset < flashOff + (long)count)
                {
                    triggerReset = true;
                    triggerOff = resetOnProgramOffset;
                    resetOnProgramOffset = -1;
                }
            }
            if (triggerReset)
            {
                this.Log(LogLevel.Info, "RP2350 flash: reset on program at 0x{0:X}", triggerOff);
                machine.RequestReset();
            }
        }

        private uint HandleGetSysInfo(uint outBuf, uint maxWords, uint flags)
        {
            if (outBuf == 0 || maxWords == 0)
            {
                return 0;
            }
            List<uint> words = new List<uint> { flags };
            if ((flags & 0x0001U) != 0)
            {
                words.Add(0x00000000U);
                words.Add(0x52503233U);
                words.Add(0x50324F54U);
            }
            if ((flags & 0x0002U) != 0) words.Add(0x00000000U);
            if ((flags & 0x0004U) != 0) words.Add((cpu is RiscV32) ? 0x00030101U : 0x00030000U);
            if ((flags & 0x0008U) != 0) words.Add(0x00000900U);
            if ((flags & 0x0010U) != 0)
            {
                words.Add(0x50325245U);
                words.Add(0x4E4F2350U);
                words.Add(0xA55A1234U);
                words.Add(0xCAFEBABEU);
            }
            uint n = (uint)Math.Min((int)maxWords, words.Count);
            for (uint i = 0; i < n; i++)
            {
                machine.SystemBus.WriteDoubleWord(outBuf + i * 4U, words[(int)i]);
            }
            return n;
        }

        private static bool IsInSram(uint addr)
        {
            return addr >= SramStart && addr < SramEnd;
        }

        private uint ReadArg(int index)
        {
            if (cpu is CortexM arm)
            {
                return (uint)arm.R[index].RawValue;
            }
            var rv = (RiscV32)cpu;
            return (uint)rv.GetRegisterUnsafe(10 + index).RawValue;
        }

        private void WriteRet(uint val)
        {
            if (cpu is CortexM arm)
            {
                arm.R[0] = RegisterValue.Create(val, 32);
            }
            else if (cpu is RiscV32 rv)
            {
                rv.SetRegisterUnsafe(10, RegisterValue.Create(val, 32));
            }
        }

        private uint ReadCallerLinkAddress()
        {
            if (cpu is CortexM arm)
            {
                return (uint)(arm.LR.RawValue & ~1UL);
            }
            var rv = (RiscV32)cpu;
            return (uint)rv.GetRegisterUnsafe(1).RawValue;
        }

        private void OnArmInterruptBegin(ulong idx)
        {
            if (idx != 5 || !(cpu is CortexM arm))
            {
                return;
            }
            uint cfsr = machine.SystemBus.ReadDoubleWord(0xE000ED28U, arm);
            if ((cfsr & 0x00090000U) == 0)
            {
                return;
            }

            ulong pc = arm.PC.RawValue;
            ushort hw0 = machine.SystemBus.ReadWord(pc);
            ushort hw1 = machine.SystemBus.ReadWord(pc + 2);
            if (!IsRp2350CoprocInsn(hw0, hw1))
            {
                return;
            }

            uint vtor = arm.VectorTableOffset;
            ulong hfAddr = machine.SystemBus.ReadDoubleWord(vtor + 12U) & ~1UL;
            lock (sync)
            {
                if (hookedArmFaults.Add((arm, hfAddr)))
                {
                    arm.AddHook(hfAddr, OnArmCoprocTrap);
                }
                armFaults[arm] = (pc, hw0, hw1);
            }
        }

        private static bool IsRp2350CoprocInsn(ushort hw0, ushort hw1)
        {
            if ((hw0 & 0xFFF0U) == 0xEE10U && (hw1 & 0x0FF0U) == 0x0430U)
            {
                return true;
            }
            if ((hw0 & 0xFF10U) == 0xEE00U && (hw1 & 0x0F10U) == 0x0010U)
            {
                return true;
            }
            if ((hw0 & 0xFFE0U) == 0xEC40U && (hw1 & 0x0F00U) == 0x0000U)
            {
                return true;
            }
            return false;
        }

        private void OnArmCoprocTrap(ICPU c, ulong addr)
        {
            ulong pc;
            uint hw0;
            uint hw1;
            var arm = (CortexM)c;
            lock (sync)
            {
                if (hookedArmFaults.Remove((arm, addr)))
                {
                    arm.RemoveHook(addr, OnArmCoprocTrap);
                }
                if (!armFaults.Remove(c, out var fault))
                {
                    return;
                }
                (pc, hw0, hw1) = fault;
            }

            cpu = c;
            uint cfsr = machine.SystemBus.ReadDoubleWord(0xE000ED28U, arm);
            machine.SystemBus.WriteDoubleWord(0xE000ED28U, cfsr & 0x00090000U, arm);
            machine.SystemBus.WriteDoubleWord(0xE000ED2CU, 0x40000000U, arm);

            // The exception frame sits on the stack the faulting code used:
            // EXC_RETURN bit 2 selects the process stack (FreeRTOS tasks run
            // on PSP), otherwise the main stack (bare-metal code, handlers).
            ulong sp = ((arm.LR.RawValue & 0x4UL) != 0)
                ? arm.GetRegister(ArmPspCurrRegister).RawValue
                : arm.SP.RawValue;
            if ((hw0 & 0xFFF0U) == 0xEE10U && (hw1 & 0x0FF0U) == 0x0430U)
            {
                int rt = (int)((hw1 >> 12) & 0xFU);
                WriteArmFaultReg(arm, sp, rt, 0U);
            }
            else if ((hw0 & 0xFF10U) == 0xEE00U && (hw1 & 0x0F10U) == 0x0010U && sio != null)
            {
                int opc1 = (int)((hw0 >> 4) & 0x7U);
                int rt = (int)((hw1 >> 12) & 0xFU);
                int crm = (int)(hw1 & 0xFU);
                uint val = ReadArmFaultReg(arm, sp, rt);
                if (opc1 <= 3 && (crm == 0 || crm == 4))
                {
                    sio.ApplyCoprocGpioOut(opc1 + (crm == 4 ? 4 : 0), val);
                }
                else if (opc1 >= 5 && opc1 <= 7 && (crm == 0 || crm == 4))
                {
                    int pin = (int)(val & 31U);
                    int op = opc1 - 4 + (crm == 4 ? 4 : 0);
                    sio.ApplyCoprocGpioOut(op, 1U << pin);
                }
            }
            else if ((hw0 & 0xFFF0U) == 0xEC40U && (hw1 & 0x0F00U) == 0x0000U && sio != null)
            {
                int rt2 = (int)(hw0 & 0xFU);
                int rt = (int)((hw1 >> 12) & 0xFU);
                int opc1 = (int)((hw1 >> 4) & 0xFU);
                int crm = (int)(hw1 & 0xFU);
                uint v0 = ReadArmFaultReg(arm, sp, rt);
                uint v1 = ReadArmFaultReg(arm, sp, rt2);
                if (opc1 <= 3 && (crm == 0 || crm == 4))
                {
                    sio.ApplyCoprocGpioOut(opc1 + (crm == 4 ? 4 : 0), v0);
                }
                else if (opc1 == 4 && (crm == 0 || crm == 4))
                {
                    if (v0 < 30U)
                    {
                        if (crm == 0) sio.SetPinOutput((int)v0, v1 != 0);
                        else sio.SetPinOe((int)v0, v1 != 0);
                    }
                }
                else if (opc1 >= 5 && opc1 <= 7 && (crm == 0 || crm == 4))
                {
                    if (v0 < 30U && v1 != 0)
                    {
                        sio.ApplyCoprocGpioOut(opc1 - 4 + (crm == 4 ? 4 : 0), 1U << (int)v0);
                    }
                }
            }

            machine.SystemBus.WriteDoubleWord(sp + 24U, (uint)(pc + 4U));
            arm.PC = RegisterValue.Create(RomRetStub | 1U, 32);
        }

        private uint ReadArmFaultReg(CortexM arm, ulong sp, int reg)
        {
            switch (reg)
            {
                case 0: return machine.SystemBus.ReadDoubleWord(sp + 0U);
                case 1: return machine.SystemBus.ReadDoubleWord(sp + 4U);
                case 2: return machine.SystemBus.ReadDoubleWord(sp + 8U);
                case 3: return machine.SystemBus.ReadDoubleWord(sp + 12U);
                case 12: return machine.SystemBus.ReadDoubleWord(sp + 16U);
                case 14: return machine.SystemBus.ReadDoubleWord(sp + 20U);
                default: return (uint)arm.R[reg].RawValue;
            }
        }

        private void WriteArmFaultReg(CortexM arm, ulong sp, int reg, uint val)
        {
            switch (reg)
            {
                case 0: machine.SystemBus.WriteDoubleWord(sp + 0U, val); break;
                case 1: machine.SystemBus.WriteDoubleWord(sp + 4U, val); break;
                case 2: machine.SystemBus.WriteDoubleWord(sp + 8U, val); break;
                case 3: machine.SystemBus.WriteDoubleWord(sp + 12U, val); break;
                case 12: machine.SystemBus.WriteDoubleWord(sp + 16U, val); break;
                case 14: machine.SystemBus.WriteDoubleWord(sp + 20U, val); break;
                default: arm.R[reg] = RegisterValue.Create(val, 32); break;
            }
        }
    }
}
