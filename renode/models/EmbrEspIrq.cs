//
// Embr ESP32-P4 twin: ESP32-P4 interrupt matrix, SYSTIMER, and HP_SYSTEM CPU interrupts.
//
using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Timers;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    // Each core's map registers (core 0 at +0x000, core 1 at +0x800) hold the
    // CPU-side line of each source; a line is high while any source routed to
    // it is high. Outputs 0..linesPerCore-1 drive core 0's lines, the next
    // linesPerCore core 1's.
    //  - ESP32-P4 (default): the CLIC interrupt id (line + 16), 64 per core;
    //    0 routes nowhere.
    //  - ESP32-S3: the Xtensa interrupt number, 32 per core (linesPerCore 32,
    //    mapMask 0x1F, resetMap 16); internalLines (the core's timer,
    //    software and profiling interrupts) take no matrix input.
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class EmbrEspIntMatrix : IDoubleWordPeripheral, IKnownSize, IGPIOReceiver, INumberedGPIOOutput
    {
        public EmbrEspIntMatrix(IMachine machine, int sources = 136, int linesPerCore = 64, uint mapMask = 0x3F,
                                uint resetMap = 0, string internalLines = "")
        {
            this.sources = sources;
            this.linesPerCore = linesPerCore;
            this.mapMask = mapMask;
            this.resetMap = resetMap;
            routesZero = linesPerCore == 32;
            deliverable = new bool[linesPerCore];
            for(var i = 0; i < linesPerCore; i++)
            {
                deliverable[i] = true;
            }
            foreach(var n in internalLines.Split(new[] { ',' }, StringSplitOptions.RemoveEmptyEntries))
            {
                deliverable[int.Parse(n.Trim())] = false;
            }
            map = new uint[2, sources];
            level = new bool[sources];
            ResetMap();
            var c = new Dictionary<int, IGPIO>();
            for(var i = 0; i < 2 * linesPerCore; i++)
            {
                c[i] = new GPIO();
            }
            Connections = c;
        }

        public IReadOnlyDictionary<int, IGPIO> Connections { get; }

        public long Size => 0x1000;

        public void OnGPIO(int number, bool value)
        {
            if(number < 0 || number >= sources)
            {
                return;
            }
            level[number] = value;
            Update();
        }

        public uint ReadDoubleWord(long offset)
        {
            var core = offset >= 0x800 ? 1 : 0;
            var idx = (int)((offset & 0x7FF) / 4);
            return idx < sources ? map[core, idx] : 0;
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            var core = offset >= 0x800 ? 1 : 0;
            var idx = (int)((offset & 0x7FF) / 4);
            if(idx < sources)
            {
                map[core, idx] = value & mapMask;
                Update();
            }
        }

        public void Reset()
        {
            ResetMap();
            Array.Clear(level, 0, level.Length);
            Update();
        }

        private void ResetMap()
        {
            for(var core = 0; core < 2; core++)
            {
                for(var s = 0; s < sources; s++)
                {
                    map[core, s] = resetMap;
                }
            }
        }

        private void Update()
        {
            var lines = new bool[2 * linesPerCore];
            for(var s = 0; s < sources; s++)
            {
                if(!level[s])
                {
                    continue;
                }
                for(var core = 0; core < 2; core++)
                {
                    var id = map[core, s];
                    if((id != 0 || routesZero) && id < linesPerCore && deliverable[id])
                    {
                        lines[core * linesPerCore + id] = true;
                    }
                }
            }
            for(var i = 0; i < 2 * linesPerCore; i++)
            {
                Connections[i].Set(lines[i]);
            }
        }

        private readonly int sources;
        private readonly int linesPerCore;
        private readonly uint mapMask;
        private readonly uint resetMap;
        private readonly bool routesZero;
        private readonly bool[] deliverable;
        private readonly uint[,] map;
        private readonly bool[] level;
    }

    // SYSTIMER: two 52-bit units counting at 16 MHz (XTAL / 2.5), three
    // comparators (one-shot or periodic), level interrupts on Target0..2.
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class EmbrEspSystimer : IDoubleWordPeripheral, IKnownSize, IEmbrEspStandsStill
    {
        public EmbrEspSystimer(IMachine machine, long frequency = 16000000)
        {
            this.machine = machine;
            clock = new EmbrEspPausableClock(machine);
            this.frequency = frequency;
            Target0 = new GPIO();
            Target1 = new GPIO();
            Target2 = new GPIO();
            targets = new[] { Target0, Target1, Target2 };
            for(var t = 0; t < 3; t++)
            {
                var target = t;
                due[t] = new LimitTimer(machine.ClockSource, 1000000, null, $"systimer-target{t}", 1, Direction.Descending,
                    enabled: false, workMode: WorkMode.OneShot, eventEnabled: true, autoUpdate: true);
                due[t].LimitReached += () =>
                {
                    lock(sync)
                    {
                        Schedule(target);
                    }
                };
            }
            Reset();
        }

        public GPIO Target0 { get; }
        public GPIO Target1 { get; }
        public GPIO Target2 { get; }

        public long Size => 0x100;

        // How many entries the machine's clock holds (examples.py checks it at the end): each timer
        // that was set again stays until its time, so a twin that leaks them has thousands.
        public int ClockEntries => System.Linq.Enumerable.Count(machine.ClockSource.GetAllClockEntries());

        public uint ReadDoubleWord(long offset)
        {
            lock(sync)
            {
                switch(offset)
                {
                case Conf: return conf;
                case Unit0Op: return 1U << 29;
                case Unit1Op: return 1U << 29;
                case Unit0ValueHi: return (uint)(snapshot[0] >> 32) & 0xFFFFF;
                case Unit0ValueLo: return (uint)snapshot[0];
                case Unit1ValueHi: return (uint)(snapshot[1] >> 32) & 0xFFFFF;
                case Unit1ValueLo: return (uint)snapshot[1];
                case IntEna: return intEna;
                case IntRaw: return intRaw;
                case IntSt: return intRaw & intEna;
                case Date: return 0x2201073;
                }
                if(offset >= Target0Hi && offset < Target0Conf)
                {
                    var t = (int)((offset - Target0Hi) / 8);
                    return (offset - Target0Hi) % 8 == 0 ? (uint)(targetPending[t] >> 32) : (uint)targetPending[t];
                }
                if(offset >= Target0Conf && offset <= Target2Conf)
                {
                    return targetConf[(offset - Target0Conf) / 4];
                }
                if(offset >= RealTarget0Lo && offset <= RealTarget2Hi)
                {
                    var t = (int)((offset - RealTarget0Lo) / 8);
                    return (offset - RealTarget0Lo) % 8 == 0 ? (uint)target[t] : (uint)(target[t] >> 32);
                }
                if(offset == Unit0LoadHi || offset == Unit0LoadLo || offset == Unit1LoadHi || offset == Unit1LoadLo)
                {
                    return loadRegs[(offset - Unit0LoadHi) / 4];
                }
                return 0;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            lock(sync)
            {
                switch(offset)
                {
                case Conf:
                    conf = value;
                    for(var t = 0; t < 3; t++)
                    {
                        Schedule(t);
                    }
                    return;
                case Unit0Op:
                    if((value & (1U << 30)) != 0)
                    {
                        snapshot[0] = Now(0);
                    }
                    return;
                case Unit1Op:
                    if((value & (1U << 30)) != 0)
                    {
                        snapshot[1] = Now(1);
                    }
                    return;
                case Unit0Load:
                    if((value & 1) != 0)
                    {
                        Load(0, ((ulong)loadRegs[0] << 32) | loadRegs[1]);
                    }
                    return;
                case Unit1Load:
                    if((value & 1) != 0)
                    {
                        Load(1, ((ulong)loadRegs[2] << 32) | loadRegs[3]);
                    }
                    return;
                case Comp0Load: case Comp1Load: case Comp2Load:
                    if((value & 1) != 0)
                    {
                        var t = (int)((offset - Comp0Load) / 4);
                        LoadComparator(t);
                    }
                    return;
                case IntEna:
                    intEna = value & 7;
                    UpdateIrq();
                    return;
                case IntClr:
                    intRaw &= ~(value & 7);
                    UpdateIrq();
                    // Level interrupts re-assert while the condition holds
                    // (alarm-miss compensation); a periodic comparator moves on.
                    return;
                }
                if(offset >= Target0Hi && offset < Target0Conf)
                {
                    var t = (int)((offset - Target0Hi) / 8);
                    if((offset - Target0Hi) % 8 == 0)
                    {
                        targetPending[t] = (targetPending[t] & 0xFFFFFFFFUL) | ((ulong)(value & 0xFFFFF) << 32);
                    }
                    else
                    {
                        targetPending[t] = (targetPending[t] & ~0xFFFFFFFFUL) | value;
                    }
                    return;
                }
                if(offset >= Target0Conf && offset <= Target2Conf)
                {
                    targetConf[(offset - Target0Conf) / 4] = value;
                    return;
                }
                if(offset == Unit0LoadHi || offset == Unit0LoadLo || offset == Unit1LoadHi || offset == Unit1LoadLo)
                {
                    loadRegs[(offset - Unit0LoadHi) / 4] = value;
                }
            }
        }

        public void Reset()
        {
            lock(sync)
            {
                conf = (1U << 30) | (1U << 31);   // unit 0 counting, clock on
                intEna = 0;
                intRaw = 0;
                Array.Clear(offsets, 0, 2);
                Array.Clear(snapshot, 0, 2);
                Array.Clear(target, 0, 3);
                Array.Clear(targetPending, 0, 3);
                Array.Clear(targetConf, 0, 3);
                Array.Clear(loadRegs, 0, 4);
                for(var t = 0; t < 3; t++)
                {
                    due[t].Enabled = false;
                }
                anchorTicks[0] = anchorTicks[1] = 0;
                anchorSeconds[0] = anchorSeconds[1] = NowSeconds();
                UpdateIrq();
            }
        }

        // Light sleep: nothing counts, and no alarm comes.
        public void Freeze()
        {
            lock(sync)
            {
                clock.Freeze();
                for(var t = 0; t < 3; t++)
                {
                    due[t].Enabled = false;
                }
            }
        }

        public void Thaw()
        {
            lock(sync)
            {
                clock.Thaw();
                for(var t = 0; t < 3; t++)
                {
                    Schedule(t);
                }
            }
        }

        private double NowSeconds() => clock.Seconds;

        private bool UnitRunning(int unit) => (conf & (1U << (30 - unit))) != 0;

        private ulong Now(int unit)
        {
            if(!UnitRunning(unit))
            {
                return anchorTicks[unit] & Mask52;
            }
            var elapsed = NowSeconds() - anchorSeconds[unit];
            return (anchorTicks[unit] + (ulong)(elapsed * frequency)) & Mask52;
        }

        private void Load(int unit, ulong value)
        {
            anchorTicks[unit] = value & Mask52;
            anchorSeconds[unit] = NowSeconds();
            for(var t = 0; t < 3; t++)
            {
                Schedule(t);
            }
        }

        private void LoadComparator(int t)
        {
            var periodic = (targetConf[t] & (1U << 30)) != 0;
            var unit = (int)(targetConf[t] >> 31);
            if(periodic)
            {
                var period = targetConf[t] & 0x3FFFFFF;
                target[t] = Now(unit) + period;
            }
            else
            {
                target[t] = targetPending[t] & Mask52;
            }
            Schedule(t);
        }

        // When comparator @p t is due: one timer each, set again at each write. A new ScheduleAction
        // at each write would stay in Renode's clock until its time, up to 10 s: thousands of them in
        // a program that sets its alarms again and again, which Renode goes through as time passes.
        private void Schedule(int t)
        {
            due[t].Enabled = false;
            if((conf & (1U << (24 - t))) == 0)
            {
                return;
            }
            var unit = (int)(targetConf[t] >> 31);
            var now = Now(unit);
            if(now >= target[t])
            {
                Fire(t);
                return;
            }
            if(!UnitRunning(unit))
            {
                return;
            }
            var us = Math.Ceiling((target[t] - now) * 1000000.0 / frequency);
            us = Math.Max(1, Math.Min(us, 10000000));
            due[t].Limit = (ulong)us;
            due[t].ResetValue();
            due[t].Enabled = true;
        }

        private void Fire(int t)
        {
            intRaw |= 1U << t;
            UpdateIrq();
            if((targetConf[t] & (1U << 30)) != 0)
            {
                var period = targetConf[t] & 0x3FFFFFF;
                if(period != 0)
                {
                    target[t] += period;
                    Schedule(t);
                }
            }
        }

        private void UpdateIrq()
        {
            for(var t = 0; t < 3; t++)
            {
                targets[t].Set((intRaw & intEna & (1U << t)) != 0);
            }
        }

        private const ulong Mask52 = (1UL << 52) - 1;
        private const long Conf = 0x00, Unit0Op = 0x04, Unit1Op = 0x08;
        private const long Unit0LoadHi = 0x0C, Unit0LoadLo = 0x10, Unit1LoadHi = 0x14, Unit1LoadLo = 0x18;
        private const long Target0Hi = 0x1C, Target0Conf = 0x34, Target2Conf = 0x3C;
        private const long Unit0ValueHi = 0x40, Unit0ValueLo = 0x44, Unit1ValueHi = 0x48, Unit1ValueLo = 0x4C;
        private const long Comp0Load = 0x50, Comp1Load = 0x54, Comp2Load = 0x58, Unit0Load = 0x5C, Unit1Load = 0x60;
        private const long IntEna = 0x64, IntRaw = 0x68, IntClr = 0x6C, IntSt = 0x70;
        private const long RealTarget0Lo = 0x74, RealTarget2Hi = 0x88, Date = 0xFC;

        private readonly IMachine machine;
        private readonly EmbrEspPausableClock clock;
        private readonly long frequency;
        private readonly GPIO[] targets;
        private readonly object sync = new object();
        private readonly ulong[] offsets = new ulong[2];
        private readonly ulong[] snapshot = new ulong[2];
        private readonly ulong[] anchorTicks = new ulong[2];
        private readonly double[] anchorSeconds = new double[2];
        private readonly ulong[] target = new ulong[3];
        private readonly ulong[] targetPending = new ulong[3];
        private readonly uint[] targetConf = new uint[3];
        private readonly uint[] loadRegs = new uint[4];
        private readonly LimitTimer[] due = new LimitTimer[3];
        private uint conf, intEna, intRaw;
    }

    // HP_SYSTEM: CPU_INT_FROM_CPU_0..3 (offsets 0x10..0x1C) drive outputs 0..3.
    public class EmbrEspP4HpSystem : EmbrEspRegs, INumberedGPIOOutput
    {
        public EmbrEspP4HpSystem(IMachine machine) : base(machine, 0x1000)
        {
            var c = new Dictionary<int, IGPIO>();
            for(var i = 0; i < 4; i++)
            {
                c[i] = new GPIO();
            }
            Connections = c;
        }

        public IReadOnlyDictionary<int, IGPIO> Connections { get; }

        // HP_SYSTEM_CPU_CORESTALLED_ST, driven by the PMU stall model.
        public void SetStalled(int core, bool stalled)
        {
            var v = Peek(CoreStalledSt);
            Poke(CoreStalledSt, stalled ? v | (1U << core) : v & ~(1U << core));
        }

        public override void Reset()
        {
            base.Reset();
            foreach(var c in Connections.Values)
            {
                c.Set(false);
            }
        }

        private const long CoreStalledSt = 0x64;

        protected override void OnWrite(long offset, uint value)
        {
            if(offset >= 0x10 && offset <= 0x1C)
            {
                Connections[(int)((offset - 0x10) / 4)].Set((value & 1) != 0);
            }
        }
    }
}
