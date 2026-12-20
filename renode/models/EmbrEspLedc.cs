//
// Embr ESP twins: LEDC PWM controller (P4 0x500D3000): 4 timers, 8
// channels, gamma fade RAM at +0x400.
//
// Timer settings (DUTY_RES, CLK_DIV 10.8 fixed point, PAUSE, RST) take
// effect on the self-clearing TIMERn_PARA_UP; the clock is LEDC_CLK_SRC_SEL
// of HP_SYS_CLKRST_PERI_CLK_CTRL22 (0 XTAL 40 MHz, 1 RC_FAST 20 MHz,
// 2 PLL_F80M). Channel settings take effect on the self-clearing
// CHn_PARA_UP; with CHn_DUTY_START (self-clearing) set, DUTY (21.4 fixed
// point) loads DUTY_R and the channel runs its gamma fade ranges (entry =
// dir/cycle/scale/num) on virtual time - num*cycle PWM periods each - then
// latches the end duty in DUTY_R and raises DUTY_CHNG_END_CHn (interrupt
// bit 4+n, IRQ = ETS_LEDC_INTR_SOURCE).
//
// The output signal LEDC_LS_SIG_OUT_PAD_OUTn (126+n, to the GPIO matrix)
// is high while the channel's duty is above 0 (a PWM waveform is not
// simulated), IDLE_LV while SIG_OUT_EN is 0 or its timer is paused.
//
// ESP32-S3 layout (`s3: true`, 0x60019000): timer DUTY_RES is bits 3:0,
// CLK_DIV from bit 4, PAUSE 22, RST 23, PARA_UP 25; the clock is
// LEDC_CONF.APB_CLK_SEL (1 APB 80 MHz, 2 RC_FAST 17.5 MHz, 3 XTAL 40 MHz); a
// fade is CHn_CONF1's single range (DUTY_INC/NUM/CYCLE/SCALE) instead of
// gamma RAM; the output signal is LEDC_LS_SIG_OUTn (73+n).
//
// Observing it: `ledc GetDutyPercent <ch>`, `ledc GetFrequency <ch>`,
// `ledc GetDuty <ch>`; read-only mirrors at +0xF00+4n (duty 0..100 % to the
// nearest percent, for EmbrPanelBridge's backlightAddress with backlightMax
// 100) and +0xF20+4n (frequency in Hz).
//
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrEspLedc : EmbrEspRegs
    {
        public EmbrEspLedc(IMachine machine, EmbrEspP4Gpio gpio = null, ulong clockSelectAddress = 0x500E609C,
                           bool s3 = false)
            : base(machine, 0x1000)
        {
            this.machine = machine;
            this.gpio = gpio;
            this.clockSelectAddress = clockSelectAddress;
            this.s3 = s3;
            timerPause = s3 ? 1U << 22 : 1U << 23;
            timerRst = s3 ? 1U << 23 : 1U << 24;
            timerParaUp = s3 ? 1U << 25 : 1U << 26;
            sigOut0 = s3 ? 73 : 126;
            IRQ = new GPIO();
        }

        public GPIO IRQ { get; }

        public uint GetDuty(int ch) => ch >= 0 && ch < Channels ? Peek(ChBase(ch) + DutyR) >> 4 : 0;

        public uint GetDutyPercent(int ch)
        {
            if(ch < 0 || ch >= Channels)
            {
                return 0;
            }
            var max = 1UL << timerRes[ChTimer(ch)];
            // To the nearest percent: LEDC duty steps are powers of two, so
            // most whole percentages fall between two of them.
            return (uint)Math.Min(100UL, ((ulong)GetDuty(ch) * 100UL + max / 2UL) / max);
        }

        public double GetFrequency(int ch)
        {
            return ch >= 0 && ch < Channels ? TimerFrequency(ChTimer(ch)) : 0;
        }

        public override void Reset()
        {
            base.Reset();
            for(var i = 0; i < Channels; i++)
            {
                fadeGen[i]++;
            }
            Array.Clear(timerRes, 0, Timers);
            Array.Clear(timerDiv, 0, Timers);
            Array.Clear(timerPaused, 0, Timers);
            IRQ.Set(false);
        }

        public override void WriteDoubleWord(long offset, uint value)
        {
            if(offset >= MirrorBase)
            {
                return;   // twin mirrors are read-only
            }
            if(offset == IntClr)
            {
                Poke(IntRaw, Peek(IntRaw) & ~value);
                UpdateIrq();
                return;
            }
            if(offset == IntRaw || offset == IntSt)
            {
                return;
            }
            if(offset < TimerBase)
            {
                var ch = (int)(offset / ChStride);
                var reg = offset % ChStride;
                if(reg == DutyR)
                {
                    return;
                }
                if(reg == Conf0)
                {
                    base.WriteDoubleWord(offset, value & ~ParaUp);
                    if((value & ParaUp) != 0)
                    {
                        ChannelUpdate(ch);
                    }
                    return;
                }
                base.WriteDoubleWord(offset, value);
                return;
            }
            if(offset >= TimerBase && offset < TimerBase + Timers * TimerStride)
            {
                var t = (int)((offset - TimerBase) / TimerStride);
                if((offset - TimerBase) % TimerStride == 0)
                {
                    base.WriteDoubleWord(offset, value & ~timerParaUp);
                    if((value & timerRst) != 0)
                    {
                        Poke(TimerBase + t * TimerStride + 4, 0);
                    }
                    timerPaused[t] = (value & timerPause) != 0;
                    if((value & timerParaUp) != 0)
                    {
                        timerRes[t] = s3 ? (int)(value & 0xF) : (int)(value & 0x1F);
                        timerDiv[t] = (value >> (s3 ? 4 : 5)) & 0x3FFFF;
                        this.Log(LogLevel.Info, "timer {0}: {1}-bit, {2:0.###} Hz", t, timerRes[t], TimerFrequency(t));
                        for(var c = 0; c < Channels; c++)
                        {
                            if(ChTimer(c) == t)
                            {
                                UpdateMirror(c);
                            }
                        }
                    }
                    UpdateOutputs();
                }
                return;
            }
            base.WriteDoubleWord(offset, value);
            if(offset == IntEna)
            {
                UpdateIrq();
            }
        }

        private void ChannelUpdate(int ch)
        {
            var conf1 = ChBase(ch) + Conf1;
            if((Peek(conf1) & DutyStart) != 0)
            {
                Poke(conf1, Peek(conf1) & ~DutyStart);
                StartDuty(ch);
            }
            UpdateOutputs();
        }

        private void StartDuty(int ch)
        {
            var start = Peek(ChBase(ch) + Duty) & 0x1FFFFFF;
            Poke(ChBase(ch) + DutyR, start);
            UpdateMirror(ch);
            var entries = s3 ? 0 : (int)(Peek(GammaConf + 4 * ch) & 0x1F);
            long duty = start >> 4;
            ulong periods = 0;
            if(s3)
            {
                var c1 = Peek(ChBase(ch) + Conf1);
                var num = (c1 >> 20) & 0x3FF;
                if(num > 0)
                {
                    duty += (((c1 >> 30) & 1) != 0 ? 1 : -1) * (long)(c1 & 0x3FF) * num;
                    periods = (ulong)Math.Max((c1 >> 10) & 0x3FF, 1U) * num;
                }
            }
            for(var i = 0; i < Math.Min(entries, 16); i++)
            {
                var e = Peek(GammaRam + ch * 0x40 + i * 4);
                var inc = (e & 1) != 0;
                var cycle = (e >> 1) & 0x3FF;
                var scale = (e >> 11) & 0x3FF;
                var num = (e >> 21) & 0x3FF;
                duty += (inc ? 1 : -1) * (long)scale * num;
                periods += (ulong)Math.Max(cycle, 1U) * Math.Max(num, 1U);
            }
            var max = (1L << timerRes[ChTimer(ch)]);
            duty = Math.Max(0, Math.Min(duty, max));
            var end = (uint)(duty << 4);
            var freq = TimerFrequency(ChTimer(ch));
            var seconds = freq > 0 ? Math.Max(periods, 1UL) / freq : 0.0;
            var gen = ++fadeGen[ch];
            this.Log(LogLevel.Info, "ch{0}: duty {1} -> {2} over {3} periods", ch, start >> 4, end >> 4, periods);
            Action finish = () =>
            {
                if(gen != fadeGen[ch])
                {
                    return;
                }
                Poke(ChBase(ch) + DutyR, end);
                UpdateMirror(ch);
                Poke(IntRaw, Peek(IntRaw) | (1U << (4 + ch)));
                UpdateIrq();
                UpdateOutputs();
            };
            var us = (ulong)Math.Ceiling(seconds * 1e6);
            if(us == 0)
            {
                finish();
            }
            else
            {
                machine.ScheduleAction(TimeInterval.FromMicroseconds(us), _ => finish());
            }
        }

        private double TimerFrequency(int t)
        {
            if(timerDiv[t] == 0)
            {
                return 0;
            }
            double clk;
            uint sel = 0;
            if(s3)
            {
                switch(Peek(LedcConf) & 0x3)
                {
                case 2: clk = 17.5e6; break;
                case 3: clk = 40e6; break;
                default: clk = 80e6; break;
                }
                return clk / (timerDiv[t] / 256.0) / (1UL << timerRes[t]);
            }
            try
            {
                sel = machine.SystemBus.ReadDoubleWord(clockSelectAddress) & 0x3;
            }
            catch(Exception)
            {
            }
            switch(sel)
            {
            case 1: clk = 20e6; break;
            case 2: clk = 80e6; break;
            default: clk = 40e6; break;
            }
            return clk / (timerDiv[t] / 256.0) / (1UL << timerRes[t]);
        }

        private void UpdateMirror(int ch)
        {
            Poke(MirrorBase + 4 * ch, GetDutyPercent(ch));
            Poke(MirrorBase + 0x20 + 4 * ch, (uint)Math.Round(GetFrequency(ch)));
        }

        private void UpdateOutputs()
        {
            if(gpio == null)
            {
                return;
            }
            for(var ch = 0; ch < Channels; ch++)
            {
                var conf0 = Peek(ChBase(ch) + Conf0);
                bool level;
                if((conf0 & SigOutEn) == 0 || timerPaused[ChTimer(ch)])
                {
                    level = (conf0 & IdleLv) != 0;
                }
                else
                {
                    level = GetDuty(ch) > 0;
                }
                gpio.SetSignalOutput(sigOut0 + ch, level);
            }
        }

        private void UpdateIrq()
        {
            var st = Peek(IntRaw) & Peek(IntEna);
            Poke(IntSt, st);
            IRQ.Set(st != 0);
        }

        private int ChTimer(int ch) => (int)(Peek(ChBase(ch) + Conf0) & 0x3);

        private static long ChBase(int ch) => ch * ChStride;

        private const int Channels = 8, Timers = 4;
        private const long ChStride = 0x14, Conf0 = 0x0, Duty = 0x8, Conf1 = 0xC, DutyR = 0x10;
        private const long TimerBase = 0xA0, TimerStride = 0x8;
        private const long IntRaw = 0xC0, IntSt = 0xC4, IntEna = 0xC8, IntClr = 0xCC;
        private const long LedcConf = 0xD0;
        private const long GammaConf = 0x100, GammaRam = 0x400, MirrorBase = 0xF00;
        private const uint SigOutEn = 1U << 2, IdleLv = 1U << 3, ParaUp = 1U << 4, DutyStart = 1U << 31;
        private readonly uint timerPause, timerRst, timerParaUp;
        private readonly int sigOut0;
        private readonly bool s3;

        private readonly IMachine machine;
        private readonly EmbrEspP4Gpio gpio;
        private readonly ulong clockSelectAddress;
        private readonly int[] timerRes = new int[Timers];
        private readonly uint[] timerDiv = new uint[Timers];
        private readonly bool[] timerPaused = new bool[Timers];
        private readonly ulong[] fadeGen = new ulong[Channels];
    }
}
