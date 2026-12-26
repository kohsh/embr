//
// EmbrStm32G4Dac.cs - STM32G474 DAC1 (RM0440 §22) and Basic Timer TIM7
// (RM0440 §30) twins for Renode.
//
// EmbrStm32G4BasicTimer: models TIM7's PSC, ARR, EGR.UG, CR1.CEN, and CR2.MMS
// (Update -> TRGO pulse on every period without needing UIE/ISR), wired to
// DAC1's trigger input.
//
// EmbrStm32G4Dac: models DAC1 channels 1 & 2 (CR, SWTRGR, DHR12R/L, DHR8R,
// DOR1/2, SR, MCR). Refuses writes to TSEL/WAVE/MAMP/MCR while EN=1 (RM0440
// §22.4.1). Logs every output sample and its emulated microsecond time:
//   dac: ch 1 value 2048 at 1250 us
// When TEN=1 and DMAEN=1, each trigger pulses DMAMUX (ch 1 -> dmamux@6,
// ch 2 -> dmamux@7) so Renode's STM32LDMA writes the next halfword into DHR,
// then latches DOR and logs the sample.
//

using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Timers;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Analog
{
    public class EmbrStm32G4BasicTimer : IDoubleWordPeripheral, IKnownSize
    {
        public EmbrStm32G4BasicTimer(IMachine machine, ulong frequency = 170000000)
        {
            this.machine = machine;
            this.frequency = frequency;
            IRQ = new GPIO();
            TRGO = new GPIO();
            timer = new LimitTimer(machine.ClockSource, frequency, this, "tim7",
                limit: 0xFFFF, direction: Direction.Ascending, enabled: false, eventEnabled: true);
            timer.LimitReached += OnUpdateEvent;
            Reset();
        }

        public GPIO IRQ { get; }
        public GPIO TRGO { get; }
        public long Size => 0x400;

        public void Reset()
        {
            timer.Enabled = false;
            cr1 = 0;
            cr2 = 0;
            dier = 0;
            sr = 0;
            psc = 0;
            arr = 0xFFFF;
            UpdateTimer();
            IRQ.Set(false);
            TRGO.Set(false);
        }

        public uint ReadDoubleWord(long offset)
        {
            switch(offset)
            {
            case 0x00: return cr1;
            case 0x04: return cr2;
            case 0x0C: return dier;
            case 0x10: return sr;
            case 0x24: return (uint)(timer.Value & 0xFFFF);
            case 0x28: return psc;
            case 0x2C: return arr;
            default: return 0;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            switch(offset)
            {
            case 0x00:
                cr1 = value;
                UpdateTimer();
                break;
            case 0x04:
                cr2 = value;
                break;
            case 0x0C:
                dier = value;
                IRQ.Set((sr & 1U) != 0 && (dier & 1U) != 0);
                break;
            case 0x10:
                sr &= value;
                IRQ.Set((sr & 1U) != 0 && (dier & 1U) != 0);
                break;
            case 0x14:
                if((value & 1U) != 0)
                {
                    timer.Value = 0;
                    UpdateTimer();
                }
                break;
            case 0x24:
                timer.Value = value & 0xFFFF;
                break;
            case 0x28:
                psc = value & 0xFFFF;
                UpdateTimer();
                break;
            case 0x2C:
                arr = value & 0xFFFF;
                UpdateTimer();
                break;
            }
        }

        private void UpdateTimer()
        {
            var wasEnabled = timer.Enabled;
            timer.Enabled = false;
            timer.Divider = psc + 1UL;
            timer.Limit = arr + 1UL;
            if((cr1 & 1U) != 0)
            {
                if(!wasEnabled)
                {
                    timer.Value = 0;
                }
                timer.Enabled = true;
            }
        }

        private void OnUpdateEvent()
        {
            sr |= 1U;
            if((dier & 1U) != 0)
            {
                IRQ.Set(true);
            }
            // RM0440 §30.4.2: CR2.MMS == 010 outputs Update event on TRGO.
            if(((cr2 >> 4) & 0x7U) == 2U)
            {
                TRGO.Set(true);
                TRGO.Set(false);
            }
        }

        private readonly IMachine machine;
        private readonly ulong frequency;
        private readonly LimitTimer timer;
        private uint cr1, cr2, dier, sr, psc, arr;
    }

    [AllowedTranslations(AllowedTranslation.WordToDoubleWord | AllowedTranslation.ByteToDoubleWord)]
    public class EmbrStm32G4Dac : IDoubleWordPeripheral, IGPIOReceiver, IKnownSize
    {
        public EmbrStm32G4Dac(IMachine machine)
        {
            this.machine = machine;
            DmaCh1 = new GPIO();
            DmaCh2 = new GPIO();
            Reset();
        }

        public GPIO DmaCh1 { get; }
        public GPIO DmaCh2 { get; }
        public long Size => 0x400;

        public void Reset()
        {
            cr = 0;
            sr = 0;
            mcr = 0;
            for(var i = 0; i < 2; i++)
            {
                dhr[i] = 0;
                dor[i] = 0;
            }
            DmaCh1.Set(false);
            DmaCh2.Set(false);
        }

        public void OnGPIO(int number, bool value)
        {
            if(!value)
            {
                return;
            }
            // Trigger number matches RM0440 Table 181 TSEL (e.g. 2 = TIM7_TRGO).
            for(var ch = 0; ch < 2; ch++)
            {
                var shift = ch * 16;
                var en = ((cr >> (shift + 0)) & 1U) != 0;
                var ten = ((cr >> (shift + 1)) & 1U) != 0;
                var tsel = (cr >> (shift + 2)) & 0xFU;
                var dmaEn = ((cr >> (shift + 12)) & 1U) != 0;
                if(!en || !ten || tsel != (uint)number)
                {
                    continue;
                }
                if(dmaEn)
                {
                    var dmaPin = ch == 0 ? DmaCh1 : DmaCh2;
                    dmaPin.Set(true);
                    dmaPin.Set(false);
                }
                LatchChannel(ch);
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            switch(offset)
            {
            case RegCr: return cr;
            case RegDhr12r1: return dhr[0];
            case RegDhr12l1: return dhr[0] << 4;
            case RegDhr8r1: return dhr[0] >> 4;
            case RegDhr12r2: return dhr[1];
            case RegDhr12l2: return dhr[1] << 4;
            case RegDhr8r2: return dhr[1] >> 4;
            case RegDor1: return dor[0];
            case RegDor2: return dor[1];
            case RegSr: return sr;
            case RegMcr: return mcr;
            default: return 0;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            switch(offset)
            {
            case RegCr:
                HandleCrWrite(value);
                break;
            case RegSwtrgr:
                HandleSwtrgr(value);
                break;
            case RegDhr12r1:
                WriteDhr(0, value & 0xFFFU);
                break;
            case RegDhr12l1:
                WriteDhr(0, (value >> 4) & 0xFFFU);
                break;
            case RegDhr8r1:
                WriteDhr(0, (value & 0xFFU) << 4);
                break;
            case RegDhr12r2:
                WriteDhr(1, value & 0xFFFU);
                break;
            case RegDhr12l2:
                WriteDhr(1, (value >> 4) & 0xFFFU);
                break;
            case RegDhr8r2:
                WriteDhr(1, (value & 0xFFU) << 4);
                break;
            case RegSr:
                sr &= ~value;
                break;
            case RegMcr:
                for(var ch = 0; ch < 2; ch++)
                {
                    var shift = ch * 16;
                    var en = ((cr >> shift) & 1U) != 0;
                    var mask = 0x7U << shift;
                    if(en && (value & mask) != (mcr & mask))
                    {
                        this.Log(LogLevel.Error, "DAC_MCR ch {0} modified while EN=1 (RM0440 §22.7.16)", ch + 1);
                    }
                    else
                    {
                        mcr = (mcr & ~mask) | (value & mask);
                    }
                }
                break;
            }
        }

        private void HandleCrWrite(uint value)
        {
            for(var ch = 0; ch < 2; ch++)
            {
                var shift = ch * 16;
                var wasEn = ((cr >> shift) & 1U) != 0;
                var protectedMask = 0x0FFCU << shift; // TSEL, WAVE, MAMP
                if(wasEn && (value & protectedMask) != (cr & protectedMask))
                {
                    this.Log(LogLevel.Error, "DAC_CR ch {0} TSEL/WAVE/MAMP modified while EN=1 (RM0440 §22.7.1)", ch + 1);
                    value = (value & ~protectedMask) | (cr & protectedMask);
                }
            }
            cr = value;
        }

        private void HandleSwtrgr(uint value)
        {
            for(var ch = 0; ch < 2; ch++)
            {
                if((value & (1U << ch)) == 0)
                {
                    continue;
                }
                var shift = ch * 16;
                var en = ((cr >> (shift + 0)) & 1U) != 0;
                var ten = ((cr >> (shift + 1)) & 1U) != 0;
                var tsel = (cr >> (shift + 2)) & 0xFU;
                if(!en || !ten || tsel != 0)
                {
                    this.Log(LogLevel.Error, "DAC_SWTRGR ch {0} triggered without EN=1, TEN=1, TSEL=0 (RM0440 §22.7.2)", ch + 1);
                    continue;
                }
                LatchChannel(ch);
            }
        }

        private void WriteDhr(int ch, uint val12)
        {
            var shift = ch * 16;
            var en = ((cr >> (shift + 0)) & 1U) != 0;
            var ten = ((cr >> (shift + 1)) & 1U) != 0;
            dhr[ch] = val12 & 0xFFFU;
            if(!en)
            {
                this.Log(LogLevel.Warning, "DAC ch {0} DHR written while EN=0 (RM0440 §22.4.1)", ch + 1);
                return;
            }
            if(!ten)
            {
                LatchChannel(ch);
            }
        }

        private void LatchChannel(int ch)
        {
            dor[ch] = dhr[ch];
            var us = (ulong)machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds;
            this.Log(LogLevel.Info, "dac: ch {0} value {1} at {2} us", ch + 1, dor[ch], us);
        }

        private const long RegCr = 0x00, RegSwtrgr = 0x04;
        private const long RegDhr12r1 = 0x08, RegDhr12l1 = 0x0C, RegDhr8r1 = 0x10;
        private const long RegDhr12r2 = 0x14, RegDhr12l2 = 0x18, RegDhr8r2 = 0x1C;
        private const long RegDor1 = 0x2C, RegDor2 = 0x30, RegSr = 0x34, RegMcr = 0x3C;

        private readonly IMachine machine;
        private readonly uint[] dhr = new uint[2];
        private readonly uint[] dor = new uint[2];
        private uint cr, sr, mcr;
    }
}
