//
// Embr RP2350 twin: POWMAN's power sequencer (RP2350 datasheet, 6.2.3), registers STATE,
// SEQ_CFG, PWRUP0..3, CURRENT_PWRUP_REQ and LAST_SWCORE_PWRUP, and the scratch registers.
// EmbrRp2350Powman passes them on.
//
// When the switched core is to go off, the sequencer waits until all cores that run are in
// wfi. A wake-up before that cancels it. Then the RAM that loses its power is overwritten
// with noise and the cores halt, until an enabled pin has its level or the always-on timer's
// alarm rings. The program then starts anew.
//
using System;
using System.Collections.Generic;
using System.Linq;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals;
using Antmicro.Renode.Peripherals.CPU;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrRp2350Sequencer : IPeripheral
    {
        public EmbrRp2350Sequencer(IMachine machine, EmbrRp2350AonTimer aonTimer)
        {
            this.machine = machine;
            this.aonTimer = aonTimer;
            aonTimer.AlarmRose += Look;
        }

        // The pins, from EmbrRp2350Powman, and what it does before the reset.
        public Func<int, bool> GetPin { get; set; }
        public Action<int, bool> SetPin { get; set; }
        public Action PowersUp { get; set; }
        public Action<bool> SetInterrupt { get; set; }

        // How long after it is off somebody presses the pin of PWRUP0 for a moment; 0: nobody.
        public uint PressUs { get; set; }

        // Always on: a reset of the chip's logic doesn't reach it.
        public void Reset()
        {
            waiting.Clear();
            state = 0;
            off = false;
            UpdateInterrupt();
            foreach(var cpu in halted)
            {
                cpu.IsHalted = false; // A reset alone doesn't do that for a RISC-V core
            }
            halted.Clear();
        }

        public static bool Has(long reg) => reg == SeqCfg || reg == State || reg == Inte || reg >= Pwrup0 && reg <= Last
                                            || IsScratch(reg);

        // With BOOT0..3 behind them, and INTE: the registers without a password.
        public static bool IsScratch(long reg) => reg >= Scratch0 && reg < Scratch0 + 4 * 12 || reg == Inte;

        public uint Read(long reg)
        {
            if(reg == Inte)
            {
                return inte;
            }
            if(IsScratch(reg))
            {
                return scratch[(reg - Scratch0) / 4];
            }
            switch(reg)
            {
            case State: return state;
            case SeqCfg: return seqCfg;
            case Request: return Requests;
            case Last: return last;
            default: return pwrup[(reg - Pwrup0) / 4] | (Level(reg) ? RawStatus : 0);
            }
        }

        // The bus has taken the password off, and an atomic alias into account; @p ones is what
        // was written before that, for the bits that a 1 clears.
        public void Write(long reg, uint value, uint ones)
        {
            if(reg == Inte)
            {
                inte = value;
                UpdateInterrupt();
                return;
            }
            if(IsScratch(reg))
            {
                scratch[(reg - Scratch0) / 4] = value;
                return;
            }
            switch(reg)
            {
            case SeqCfg: seqCfg = value; return;
            case Request:
            case Last: return;
            case State:
                state &= ~(ones & (Ignored | WhileWaiting));
                UpdateInterrupt();
                if((value & 0xF0) != (state & 0xF0) || (ones & 0xF0) != 0)
                {
                    Ask(value & 0xF0);
                }
                return;
            default:
                if((value & ModeEdge) != 0)
                {
                    this.Log(LogLevel.Error, "WRONG, edges aren't modelled");
                }
                pwrup[(reg - Pwrup0) / 4] = value & 0x1FF;
                Look();
                return;
            }
        }

        public void OnPin(int pin, bool level) => Look();

        private void Ask(uint request)
        {
            state = (state & ~(0xF0U | Waiting | BadRequest)) | request;
            waiting.Clear();
            if((request & CoreOff) == 0)
            {
                return; // Back to what it is
            }
            if((request & 0x70) != 0x70)
            {
                this.Log(LogLevel.Error, "WRONG, only P1.7 is modelled: all off");
            }
            if(Requests != 0)
            {
                state |= Ignored;
                return;
            }
            state |= Waiting;
            foreach(var cpu in machine.SystemBus.GetCPUs().OfType<TranslationCPU>().Where(c => !c.IsHalted))
            {
                waiting.Add(cpu);
                if(hooked.Add(cpu))
                {
                    cpu.AddHookAtWfiStateChange(asleep => OnWfi(cpu, asleep));
                }
            }
        }

        private void OnWfi(TranslationCPU cpu, bool asleep)
        {
            if((state & Waiting) == 0 || off)
            {
                return;
            }
            if(!asleep)
            {
                waiting.Add(cpu);
            }
            else if(waiting.Remove(cpu) && waiting.Count == 0)
            {
                TurnOff();
            }
        }

        private void TurnOff()
        {
            off = true;
            state &= ~Waiting;
            this.Log(LogLevel.Info, "sequencer: off at {0} us", NowUs);
            foreach(var cpu in machine.SystemBus.GetCPUs().OfType<BaseCPU>().Where(c => !c.IsHalted))
            {
                cpu.IsHalted = true;
                halted.Add(cpu);
            }
            var noise = new byte[RamBytes];
            new Random((int)++offs).NextBytes(noise);
            machine.SystemBus.WriteBytes(noise, Ram);
            if((aonTimer.Read(EmbrRp2350AonTimer.Control) & OnAlarm) != OnAlarm && pwrup.All(p => (p & Enable) == 0))
            {
                this.Log(LogLevel.Error, "WRONG, nothing will turn it on");
            }
            var mine = offs;
            if(PressUs != 0)
            {
                machine.ScheduleAction(TimeInterval.FromMicroseconds(PressUs), _ =>
                {
                    if(off && mine == offs)
                    {
                        var pin = (int)(pwrup[0] & 0x3F);
                        SetPin(pin, true);
                        SetPin(pin, false);
                    }
                });
            }
            Look();
        }

        // Whether something asks for power right now.
        private void Look()
        {
            var requests = Requests;
            if(requests == 0)
            {
                return;
            }
            if(!off)
            {
                if((state & Waiting) != 0)
                {
                    state = (state & ~Waiting) | WhileWaiting | Ignored;
                    waiting.Clear();
                    UpdateInterrupt();
                }
                return;
            }
            off = false;
            last = requests;
            this.Log(LogLevel.Info, "sequencer: on at {0} us", NowUs);
            PowersUp?.Invoke();
            machine.RequestReset();
        }

        // Only the one that says that a wake-up was faster than the way down.
        private void UpdateInterrupt() => SetInterrupt?.Invoke((inte & 8) != 0 && (state & WhileWaiting) != 0);

        private bool Level(long reg)
        {
            var it = pwrup[(reg - Pwrup0) / 4];
            return (it & Enable) != 0 && GetPin((int)(it & 0x3F));
        }

        // One bit for each source, from bit 1 on: four pins, the debugger, the alarm.
        private uint Requests
        {
            get
            {
                var all = 0U;
                for(var i = 0; i < pwrup.Length; i++)
                {
                    if((pwrup[i] & Enable) != 0 && GetPin((int)(pwrup[i] & 0x3F)) == ((pwrup[i] & High) != 0))
                    {
                        all |= 2U << i;
                    }
                }
                var timer = aonTimer.Read(EmbrRp2350AonTimer.Control);
                return (timer & (OnAlarm | AlarmFlag)) == (OnAlarm | AlarmFlag) ? all | 1U << 6 : all;
            }
        }

        private ulong NowUs => (ulong)machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds;

        private const long SeqCfg = 0x34, State = 0x38, Pwrup0 = 0x8C, Request = 0x9C, Last = 0xA0, Scratch0 = 0xB0, Inte = 0xE4;
        private const uint CoreOff = 0x80, Ignored = 1U << 8, WhileWaiting = 1U << 9, BadRequest = 1U << 10, Waiting = 1U << 12;
        private const uint Enable = 1U << 6, High = 1U << 7, ModeEdge = 1U << 8, RawStatus = 1U << 10;
        private const uint OnAlarm = 1U << 1 | 1U << 4 | 1U << 5, AlarmFlag = 1U << 6;
        private const ulong Ram = 0x20000000;
        private const int RamBytes = 0x82000;

        private readonly IMachine machine;
        private readonly EmbrRp2350AonTimer aonTimer;
        private readonly uint[] pwrup = { 0x3F, 0x3F, 0x3F, 0x3F };
        private readonly uint[] scratch = new uint[12];
        private readonly HashSet<TranslationCPU> waiting = new HashSet<TranslationCPU>();
        private readonly HashSet<TranslationCPU> hooked = new HashSet<TranslationCPU>();
        private readonly List<BaseCPU> halted = new List<BaseCPU>();
        private uint state, seqCfg = 0x1011F0, last, offs, inte;
        private bool off;
    }
}
