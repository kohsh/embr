//
// Embr ESP32-P4 twin: GPIO + GPIO matrix (0x500E0000) and IO_MUX
// (0x500E1000) as one 0x2000 block, 55 pads (GPIO0..54).
//
// Pads out: a pad drives Connections[n] while its output is enabled. Its
// level comes from FUNCn_OUT_SEL_CFG: OUT_SEL 256 is GPIO_OUT bit n,
// anything else is that peripheral output signal (SetSignalOutput, from the
// LEDC/GPSPI twins), inverted by OUT_INV_SEL; OE_SEL picks GPIO_ENABLE (1)
// or the peripheral's own enable (0, taken as enabled; OUT_SEL 256 always
// uses GPIO_ENABLE).
// Pads in: OnGPIO(n, level) drives pad n from outside (encoders, buttons);
// an undriven pad reads its own output while enabled, else its IO_MUX pull
// (FUN_WPU high, FUN_WPD/none low). GPIO_IN/IN1 read the pads.
// Peripheral input signals (FUNCm_IN_SEL_CFG, m < 256) with SIG_IN_SEL=1
// follow pad IN_SEL (0x3F constant 1, 0x3E constant 0) xor IN_INV_SEL; a
// change is delivered to the sinks registered for the signal (e.g. PCNT).
// Pad interrupts: PINn INT_TYPE (1 rising, 2 falling, 3 any, 4 low, 5 high)
// latch GPIO_STATUS (W1TS/W1TC); INT_ENA bit 0 routes a pad to GPIO_INTR_0,
// which drives IRQ (ETS_GPIO_INTR0_SOURCE).
//
// ESP32-S3 layout (`s3: true`): 49 pads, FUNCm_IN_SEL_CFG at 0x154,
// FUNCn_OUT_SEL_CFG at 0x554, PCPU_INT1 at 0x68, constant inputs 0x38 (1) and
// 0x3C (0); IO_MUX (0x60009000) is the block's +0x1000 half, so register the
// GPIO half at <0x60004000, +0x1000> and IO_MUX with EmbrEspIoMux.
// `pullUps`: pads whose IO_MUX FUN_WPU is set at reset (the S3's GPIO0).
//
// Monitor: `gpio SetPin <n> <true|false>`, `gpio ReleasePin <n>`,
// `gpio GetPin <n>` (pad level), `gpio GetOutput <n>` (driven level).
//
using System;
using System.Collections.Generic;
using System.Linq;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public interface IEmbrEspSignalSink
    {
        void OnInputSignal(int signal, bool level);
    }

    // IO_MUX registered apart from GPIO (ESP32-S3: 0x60009000): forwards to
    // the GPIO twin's +0x1000 half.
    public class EmbrEspIoMux : IDoubleWordPeripheral, IKnownSize
    {
        public EmbrEspIoMux(IMachine machine, EmbrEspP4Gpio gpio)
        {
            this.gpio = gpio;
        }

        public long Size => 0x1000;

        public uint ReadDoubleWord(long offset) => gpio.ReadDoubleWord(0x1000 + offset);

        public void WriteDoubleWord(long offset, uint value) => gpio.WriteDoubleWord(0x1000 + offset, value);

        public void Reset()
        {
        }

        private readonly EmbrEspP4Gpio gpio;
    }

    public class EmbrEspP4Gpio : EmbrEspRegs, INumberedGPIOOutput, IGPIOReceiver, IEmbrEspWakePins
    {
        public EmbrEspP4Gpio(IMachine machine, uint strapping = 0x30F, bool s3 = false, ulong pullUps = 0)
            : base(machine, 0x2000)
        {
            this.machine = machine;
            this.pullUps = pullUps;
            Pins = s3 ? 49 : 55;
            HighMask = (1U << (Pins - 32)) - 1;
            FuncInSel = s3 ? 0x154 : 0x158;
            FuncOutSel = s3 ? 0x554 : 0x558;
            Intr1_0 = s3 ? 0x68 : 0x60;
            constOne = s3 ? 0x38 : 0x3F;
            constZero = s3 ? 0x3C : 0x3E;
            var c = new Dictionary<int, IGPIO>();
            for(var i = 0; i < Pins; i++)
            {
                c[i] = new GPIO();
            }
            Connections = c;
            IRQ = new GPIO();
            Preset(Strap, strapping);
            ResetState();
        }

        public IReadOnlyDictionary<int, IGPIO> Connections { get; }

        public GPIO IRQ { get; }

        // Light sleep: PINn's WAKEUP_ENABLE, which only works by level.
        public event Action PadChanged;
        public bool HasWakePin => Enumerable.Range(0, Pins).Any(CanWake);
        public bool IsWakePinActive => Enumerable.Range(0, Pins).Any(p => CanWake(p) && pad[p] == (((Peek(PinReg + 4 * p) >> 7) & 7) == 5));

        private bool CanWake(int p)
        {
            var type = (Peek(PinReg + 4 * p) >> 7) & 7;
            return (Peek(PinReg + 4 * p) & (1U << 10)) != 0 && (type == 4 || type == 5);
        }

        public void RegisterSignalSink(IEmbrEspSignalSink sink, int firstSignal, int count)
        {
            for(var s = firstSignal; s < firstSignal + count && s < InSignals; s++)
            {
                sinks[s] = sink;
            }
        }

        public void SetSignalOutput(int signal, bool level)
        {
            lock(sync)
            {
                if(signal < 0 || signal >= OutSignals || sigOut[signal] == level)
                {
                    return;
                }
                sigOut[signal] = level;
                for(var p = 0; p < Pins; p++)
                {
                    if((Peek(FuncOutSel + 4 * p) & 0x1FF) == (uint)signal)
                    {
                        UpdatePin(p);
                    }
                }
            }
        }

        public void OnGPIO(int number, bool value)
        {
            lock(sync)
            {
                if(number < 0 || number >= Pins)
                {
                    return;
                }
                external[number] = value;
                UpdatePin(number);
            }
        }

        public void SetPin(int number, bool value) => OnGPIO(number, value);

        public void ReleasePin(int number)
        {
            lock(sync)
            {
                if(number >= 0 && number < Pins)
                {
                    external[number] = null;
                    UpdatePin(number);
                }
            }
        }

        public bool GetPin(int number) => number >= 0 && number < Pins && pad[number];

        public bool GetOutput(int number) => number >= 0 && number < Pins && driven[number] && outLevel[number];

        public override void Reset()
        {
            base.Reset();
            lock(sync)
            {
                ResetState();
            }
            IRQ.Set(false);
        }

        public override void WriteDoubleWord(long offset, uint value)
        {
            lock(sync)
            {
                switch(offset)
                {
                case Out: SetWord(Out, value, 0); return;
                case OutW1ts: SetWord(Out, Peek(Out) | value, 0); return;
                case OutW1tc: SetWord(Out, Peek(Out) & ~value, 0); return;
                case Out1: SetWord(Out1, value & HighMask, 32); return;
                case Out1W1ts: SetWord(Out1, (Peek(Out1) | value) & HighMask, 32); return;
                case Out1W1tc: SetWord(Out1, Peek(Out1) & ~value, 32); return;
                case Enable: SetWord(Enable, value, 0); return;
                case EnableW1ts: SetWord(Enable, Peek(Enable) | value, 0); return;
                case EnableW1tc: SetWord(Enable, Peek(Enable) & ~value, 0); return;
                case Enable1: SetWord(Enable1, value & HighMask, 32); return;
                case Enable1W1ts: SetWord(Enable1, (Peek(Enable1) | value) & HighMask, 32); return;
                case Enable1W1tc: SetWord(Enable1, Peek(Enable1) & ~value, 32); return;
                case Strap: case In: case In1: return;   // read-only
                case Status: Poke(Status, value); UpdateIrq(); return;
                case StatusW1ts: Poke(Status, Peek(Status) | value); UpdateIrq(); return;
                case StatusW1tc: Poke(Status, Peek(Status) & ~value); UpdateIrq(); return;
                case Status1: Poke(Status1, value & HighMask); UpdateIrq(); return;
                case Status1W1ts: Poke(Status1, (Peek(Status1) | value) & HighMask); UpdateIrq(); return;
                case Status1W1tc: Poke(Status1, Peek(Status1) & ~value); UpdateIrq(); return;
                }
                base.WriteDoubleWord(offset, value);
                if(offset >= PinReg && offset < PinReg + 4 * Pins)
                {
                    UpdateIrq();
                }
                else if(offset >= FuncInSel && offset < FuncInSel + 4 * InSignals)
                {
                    UpdateSignal((int)((offset - FuncInSel) / 4));
                }
                else if(offset >= FuncOutSel && offset < FuncOutSel + 4 * Pins)
                {
                    UpdatePin((int)((offset - FuncOutSel) / 4));
                }
                else if(offset >= IoMux + 4 && offset < IoMux + 4 + 4 * Pins)
                {
                    UpdatePin((int)((offset - IoMux - 4) / 4));
                }
            }
        }

        private void ResetState()
        {
            Array.Clear(sigOut, 0, sigOut.Length);
            for(var p = 0; p < Pins; p++)
            {
                external[p] = null;
                // FUNCn_OUT_SEL_CFG resets to the GPIO_OUT selection (OUT_SEL 256).
                Poke(FuncOutSel + 4 * p, 256U);
                if(((pullUps >> p) & 1) != 0)
                {
                    Poke(IoMux + 4 + 4 * p, Peek(IoMux + 4 + 4 * p) | (1U << 8));   // FUN_WPU
                }
            }
            for(var p = 0; p < Pins; p++)
            {
                UpdatePin(p);
            }
        }

        private void SetWord(long reg, uint value, int firstPin)
        {
            var old = Peek(reg);
            Poke(reg, value);
            var changed = old ^ value;
            for(var b = 0; b < 32 && firstPin + b < Pins; b++)
            {
                if((changed & (1U << b)) != 0)
                {
                    UpdatePin(firstPin + b);
                }
            }
        }

        private bool BitOf(long reg0, long reg1, int pin)
        {
            return pin < 32 ? ((Peek(reg0) >> pin) & 1) != 0 : ((Peek(reg1) >> (pin - 32)) & 1) != 0;
        }

        private void UpdatePin(int p)
        {
            var cfg = Peek(FuncOutSel + 4 * p);
            var sel = (int)(cfg & 0x1FF);
            var level = sel == 256 ? BitOf(Out, Out1, p) : (sel < OutSignals && sigOut[sel]);
            if((cfg & (1U << 9)) != 0)
            {
                level = !level;
            }
            // OE: GPIO_ENABLE for the plain GPIO selection or with OE_SEL, else the peripheral's enable.
            var oe = (sel == 256 || (cfg & (1U << 10)) != 0) ? BitOf(Enable, Enable1, p) : true;
            if(oe && (!driven[p] || outLevel[p] != level))
            {
                driven[p] = true;
                outLevel[p] = level;
                Connections[p].Set(level);
            }
            else if(!oe)
            {
                driven[p] = false;
            }

            bool newPad;
            if(external[p].HasValue)
            {
                newPad = external[p].Value;
            }
            else if(driven[p])
            {
                newPad = outLevel[p];
            }
            else
            {
                newPad = (Peek(IoMux + 4 + 4 * p) & (1U << 8)) != 0;   // FUN_WPU
            }
            var old = pad[p];
            pad[p] = newPad;
            var inReg = p < 32 ? In : In1;
            var bit = 1U << (p & 31);
            Poke(inReg, newPad ? Peek(inReg) | bit : Peek(inReg) & ~bit);
            if(old != newPad || !initialised[p])
            {
                initialised[p] = true;
                PadInterrupt(p, old, newPad);
                PadChanged?.Invoke();
                for(var s = 0; s < InSignals; s++)
                {
                    if(sinks[s] != null && (Peek(FuncInSel + 4 * s) & 0x3F) == (uint)p)
                    {
                        UpdateSignal(s);
                    }
                }
            }
        }

        private void UpdateSignal(int s)
        {
            if(s < 0 || s >= InSignals)
            {
                return;
            }
            var cfg = Peek(FuncInSel + 4 * s);
            var sel = (int)(cfg & 0x3F);
            bool level;
            if(sel == constOne)
            {
                level = true;
            }
            else if(sel == constZero || sel >= Pins)
            {
                level = false;
            }
            else
            {
                level = pad[sel];
            }
            if((cfg & (1U << 6)) != 0)
            {
                level = !level;
            }
            if((cfg & (1U << 7)) == 0)
            {
                level = false;   // routed through IO_MUX directly: not modelled
            }
            if(sigIn[s] != level)
            {
                sigIn[s] = level;
                sinks[s]?.OnInputSignal(s, level);
            }
        }

        private void PadInterrupt(int p, bool oldLevel, bool level)
        {
            var type = (Peek(PinReg + 4 * p) >> 7) & 0x7;
            bool fire;
            switch(type)
            {
            case 1: fire = !oldLevel && level; break;
            case 2: fire = oldLevel && !level; break;
            case 3: fire = oldLevel != level; break;
            case 4: fire = !level; break;
            case 5: fire = level; break;
            default: fire = false; break;
            }
            if(fire)
            {
                var reg = p < 32 ? Status : Status1;
                Poke(reg, Peek(reg) | (1U << (p & 31)));
                UpdateIrq();
            }
        }

        private void UpdateIrq()
        {
            uint en0 = 0, en1 = 0;
            for(var p = 0; p < Pins; p++)
            {
                var pinCfg = Peek(PinReg + 4 * p);
                if(((pinCfg >> 13) & 1) != 0)
                {
                    if(p < 32) { en0 |= 1U << p; } else { en1 |= 1U << (p - 32); }
                }
                // Level types re-latch while the level holds.
                var type = (pinCfg >> 7) & 0x7;
                if((type == 4 && !pad[p]) || (type == 5 && pad[p]))
                {
                    var reg = p < 32 ? Status : Status1;
                    Poke(reg, Peek(reg) | (1U << (p & 31)));
                }
            }
            var i0 = Peek(Status) & en0;
            var i1 = Peek(Status1) & en1;
            Poke(Intr0, i0);
            Poke(Intr1_0, i1);
            IRQ.Set((i0 | i1) != 0);
        }

        private const int MaxPins = 55;
        private readonly int Pins;
        private const int InSignals = 256;
        private const int OutSignals = 256;
        private readonly uint HighMask;
        private readonly long FuncInSel, FuncOutSel, Intr1_0;
        private readonly int constOne, constZero;
        private readonly ulong pullUps;

        private const long Out = 0x04, OutW1ts = 0x08, OutW1tc = 0x0C;
        private const long Out1 = 0x10, Out1W1ts = 0x14, Out1W1tc = 0x18;
        private const long Enable = 0x20, EnableW1ts = 0x24, EnableW1tc = 0x28;
        private const long Enable1 = 0x2C, Enable1W1ts = 0x30, Enable1W1tc = 0x34;
        private const long Strap = 0x38, In = 0x3C, In1 = 0x40;
        private const long Status = 0x44, StatusW1ts = 0x48, StatusW1tc = 0x4C;
        private const long Status1 = 0x50, Status1W1ts = 0x54, Status1W1tc = 0x58;
        private const long Intr0 = 0x5C;
        private const long PinReg = 0x74;
        private const long IoMux = 0x1000;

        private readonly IMachine machine;
        private readonly object sync = new object();
        private readonly bool?[] external = new bool?[MaxPins];
        private readonly bool[] pad = new bool[MaxPins];
        private readonly bool[] initialised = new bool[MaxPins];
        private readonly bool[] driven = new bool[MaxPins];
        private readonly bool[] outLevel = new bool[MaxPins];
        private readonly bool[] sigOut = new bool[OutSignals];
        private readonly bool[] sigIn = new bool[InSignals];
        private readonly IEmbrEspSignalSink[] sinks = new IEmbrEspSignalSink[InSignals];
    }
}
