//
// Embr ESP32-P4 twin: PCNT pulse counter (0x500C9000): 4 units x 2
// channels, each counting edges of its signal input gated by its control
// input, both taken from the GPIO matrix (PCNT_SIG_CHc_PAD_INu = 141+4c+u,
// PCNT_CTRL_CHc_PAD_INu = 149+4c+u).
//
// Per channel (UNITu_CONF0): POS/NEG_MODE (0 hold, 1 increase, 2 decrease)
// act on rising/falling edges of the signal; HCTRL/LCTRL_MODE (0 keep,
// 1 invert, 2 hold) modify them by the control level - the decoding ESP-IDF's
// pulse_cnt driver programs for x1/x2/x4 quadrature. CTRL PULSE_CNT_RST_Uu
// holds a unit at 0, CNT_PAUSE_Uu stops it; the glitch filter is accepted
// but not timed (the twin's encoders produce clean edges).
// Events (enabled by THR_*_EN_Uu): count == THRES0/THRES1, count reaching
// 0, count reaching H_LIM/L_LIM (the count then returns to 0). An event
// latches STATUS_Uu (ZERO_MODE plus the *_LAT bit of that event) and raises
// CNT_THR_EVENT_Uu (IRQ = ETS_PCNT_INTR_SOURCE).
//
// Monitor: `pcnt GetCount <unit>`, `pcnt InjectSteps <unit> <steps>`
// (adds signed counts directly, as if decoded, firing events).
//
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrEspPcnt : EmbrEspRegs, IEmbrEspSignalSink
    {
        // signalBase: the first GPIO-matrix input signal. P4 (141): signal
        // ch0 of units 0..3, then signal ch1, control ch0, control ch1. S3
        // (`perUnitSignals`, 33): per unit, signal ch0, signal ch1, control
        // ch0, control ch1.
        public EmbrEspPcnt(IMachine machine, EmbrEspP4Gpio gpio, int signalBase = 141, bool perUnitSignals = false)
            : base(machine, 0x1000)
        {
            SigBase = signalBase;
            this.perUnitSignals = perUnitSignals;
            IRQ = new GPIO();
            gpio?.RegisterSignalSink(this, SigBase, 16);
        }

        public GPIO IRQ { get; }

        public int GetCount(int unit) => unit >= 0 && unit < Units ? count[unit] : 0;

        public void InjectSteps(int unit, int steps)
        {
            lock(sync)
            {
                var dir = steps > 0 ? 1 : -1;
                for(var i = 0; i < Math.Abs(steps); i++)
                {
                    Step(unit, dir);
                }
            }
        }

        public override void Reset()
        {
            base.Reset();
            lock(sync)
            {
                Array.Clear(count, 0, Units);
                Array.Clear(sigLevel, 0, sigLevel.Length);
                Array.Clear(ctrlLevel, 0, ctrlLevel.Length);
            }
            IRQ.Set(false);
        }

        public void OnInputSignal(int signal, bool level)
        {
            lock(sync)
            {
                var idx = signal - SigBase;
                if(idx < 0 || idx >= 16)
                {
                    return;
                }
                var ctrl = perUnitSignals ? (idx % 4) >= 2 : idx >= 8;
                var ch = perUnitSignals ? idx % 2 : (idx % 8) / 4;
                var unit = perUnitSignals ? idx / 4 : idx % 4;
                if(ctrl)
                {
                    ctrlLevel[unit, ch] = level;
                    return;
                }
                var old = sigLevel[unit, ch];
                sigLevel[unit, ch] = level;
                if(old == level)
                {
                    return;
                }
                var conf0 = Peek(UnitBase(unit));
                var shift = 16 + 8 * ch;
                var edgeMode = (int)((conf0 >> (shift + (level ? 2 : 0))) & 0x3);   // NEG at +0, POS at +2
                var levelMode = (int)((conf0 >> (shift + (ctrlLevel[unit, ch] ? 4 : 6))) & 0x3);
                int dir = edgeMode == 1 ? 1 : edgeMode == 2 ? -1 : 0;
                if(levelMode == 1)
                {
                    dir = -dir;
                }
                else if(levelMode == 2)
                {
                    dir = 0;
                }
                if(dir != 0)
                {
                    Step(unit, dir);
                }
            }
        }

        public override void WriteDoubleWord(long offset, uint value)
        {
            lock(sync)
            {
                if(offset >= Cnt && offset < Cnt + 4 * Units)
                {
                    return;   // read-only
                }
                if(offset == IntClr)
                {
                    Poke(IntRaw, Peek(IntRaw) & ~value);
                    UpdateIrq();
                    return;
                }
                if(offset == IntRaw || offset == IntSt || (offset >= Status && offset < Status + 4 * Units))
                {
                    return;
                }
                base.WriteDoubleWord(offset, value);
                if(offset == Ctrl)
                {
                    for(var u = 0; u < Units; u++)
                    {
                        if((value & (1U << (2 * u))) != 0)
                        {
                            SetCount(u, 0);
                        }
                    }
                }
                else if(offset == IntEna)
                {
                    UpdateIrq();
                }
            }
        }

        private void Step(int unit, int dir)
        {
            var ctrl = Peek(Ctrl);
            if((ctrl & (1U << (2 * unit))) != 0 || (ctrl & (1U << (2 * unit + 1))) != 0)
            {
                return;   // held in reset or paused
            }
            var conf0 = Peek(UnitBase(unit));
            var conf1 = Peek(UnitBase(unit) + 4);
            var conf2 = Peek(UnitBase(unit) + 8);
            var hLim = (short)(conf2 & 0xFFFF);
            var lLim = (short)(conf2 >> 16);
            var thres0 = (short)(conf1 & 0xFFFF);
            var thres1 = (short)(conf1 >> 16);
            var old = count[unit];
            var next = old + dir;
            uint lat = 0;
            if((conf0 & (1U << 12)) != 0 && hLim > 0 && next >= hLim)
            {
                lat |= HLimLat;
                next = 0;
            }
            else if((conf0 & (1U << 13)) != 0 && lLim < 0 && next <= lLim)
            {
                lat |= LLimLat;
                next = 0;
            }
            else
            {
                if((conf0 & (1U << 14)) != 0 && next == thres0)
                {
                    lat |= Thres0Lat;
                }
                if((conf0 & (1U << 15)) != 0 && next == thres1)
                {
                    lat |= Thres1Lat;
                }
                if((conf0 & (1U << 11)) != 0 && next == 0)
                {
                    lat |= ZeroLat;
                }
            }
            SetCount(unit, next);
            if(lat != 0)
            {
                uint zeroMode = next == 0 ? (old > 0 ? 0U : 1U) : next < 0 ? 2U : 3U;
                Poke(Status + 4 * unit, lat | zeroMode);
                Poke(IntRaw, Peek(IntRaw) | (1U << unit));
                UpdateIrq();
            }
        }

        private void SetCount(int unit, int value)
        {
            count[unit] = value;
            Poke(Cnt + 4 * unit, (uint)(ushort)(short)value);
        }

        private void UpdateIrq()
        {
            var st = Peek(IntRaw) & Peek(IntEna);
            Poke(IntSt, st);
            IRQ.Set(st != 0);
        }

        private static long UnitBase(int unit) => unit * 0xC;

        private const int Units = 4;
        private readonly int SigBase;
        private readonly bool perUnitSignals;
        private const long Cnt = 0x30, IntRaw = 0x40, IntSt = 0x44, IntEna = 0x48, IntClr = 0x4C;
        private const long Status = 0x50, Ctrl = 0x60;
        private const uint Thres1Lat = 1U << 2, Thres0Lat = 1U << 3, LLimLat = 1U << 4, HLimLat = 1U << 5, ZeroLat = 1U << 6;

        private readonly object sync = new object();
        private readonly int[] count = new int[Units];
        private readonly bool[,] sigLevel = new bool[Units, 2];
        private readonly bool[,] ctrlLevel = new bool[Units, 2];
    }
}
