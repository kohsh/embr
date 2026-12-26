//
// EmbrStm32G4Rng.cs - STM32G474 hardware RNG twin (RM0440 §31).
//
// Models RNG_CR (0x00), RNG_SR (0x04), RNG_DR (0x08). Refuses reads of RNG_DR
// when RNGEN == 0 or DRDY == 0 (logs an error and returns 0). Supports
// InjectSeedErrorAfter / InjectClockErrorAfter so examples and tests can verify
// hardware fault detection and RM0440 §31.3.7 recovery (clear SEIS/CEIS by
// writing 0 and cycle RNGEN).
//

using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrStm32G4Rng : IDoubleWordPeripheral, IKnownSize
    {
        public EmbrStm32G4Rng(IMachine machine)
        {
            this.machine = machine;
            IRQ = new GPIO();
            Reset();
        }

        public GPIO IRQ { get; }
        public long Size => 0x400;

        public void InjectSeedErrorAfter(uint reads)
        {
            seedErrorArmed = true;
            seedErrorAt = validReads + reads;
        }

        public void InjectClockErrorAfter(uint reads)
        {
            clockErrorArmed = true;
            clockErrorAt = validReads + reads;
        }

        public void Reset()
        {
            cr = 0;
            drdy = false;
            cecs = false;
            secs = false;
            ceis = false;
            seis = false;
            currentWord = 0;
            validReads = 0;
            seedErrorArmed = false;
            clockErrorArmed = false;
            prngState = 0x9E3779B97F4A7C15UL;
            UpdateIrq();
        }

        public uint ReadDoubleWord(long offset)
        {
            switch(offset)
            {
            case RegCr:
                return cr;
            case RegSr:
                CheckErrorTriggers();
                if((cr & CrRngen) != 0 && !secs && !cecs && !drdy)
                {
                    currentWord = NextRandomWord();
                    drdy = true;
                }
                return (drdy ? SrDrdy : 0U)
                     | (cecs ? SrCecs : 0U)
                     | (secs ? SrSecs : 0U)
                     | (ceis ? SrCeis : 0U)
                     | (seis ? SrSeis : 0U);
            case RegDr:
                if((cr & CrRngen) == 0 || !drdy || secs || cecs)
                {
                    this.Log(LogLevel.Error, "RNG_DR read while RNGEN=0 or DRDY=0 (RM0440 §31.3.2)");
                    return 0;
                }
                drdy = false;
                validReads++;
                var val = currentWord;
                CheckErrorTriggers();
                return val;
            default:
                this.Log(LogLevel.Warning, "Unhandled RNG read at 0x{0:X}", offset);
                return 0;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            switch(offset)
            {
            case RegCr:
                if((value & ~CrValidMask) != 0)
                {
                    this.Log(LogLevel.Error, "Write to reserved RNG_CR bits: 0x{0:X8}", value);
                }
                var wasEnabled = (cr & CrRngen) != 0;
                cr = value & CrValidMask;
                var nowEnabled = (cr & CrRngen) != 0;
                if(!nowEnabled)
                {
                    drdy = false;
                }
                else if(!wasEnabled && nowEnabled)
                {
                    // RM0440 §31.3.7: cycling RNGEN after clearing SEIS/CEIS recovers.
                    if(secs && !seis)
                    {
                        secs = false;
                        this.Log(LogLevel.Info, "rng: seed error recovered");
                    }
                    if(cecs && !ceis)
                    {
                        cecs = false;
                        this.Log(LogLevel.Info, "rng: clock error recovered");
                    }
                }
                UpdateIrq();
                break;
            case RegSr:
                // RM0440 §31.6.2: SEIS and CEIS are rc_w0 (cleared by writing 0).
                if((value & SrSeis) == 0)
                {
                    seis = false;
                }
                if((value & SrCeis) == 0)
                {
                    ceis = false;
                }
                UpdateIrq();
                break;
            case RegDr:
                this.Log(LogLevel.Error, "Write to read-only RNG_DR (RM0440 §31.6.3)");
                break;
            default:
                this.Log(LogLevel.Warning, "Unhandled RNG write at 0x{0:X} = 0x{1:X8}", offset, value);
                break;
            }
        }

        private void CheckErrorTriggers()
        {
            if((cr & CrRngen) == 0)
            {
                return;
            }
            if(seedErrorArmed && validReads >= seedErrorAt)
            {
                seedErrorArmed = false;
                secs = true;
                seis = true;
                drdy = false;
                this.Log(LogLevel.Info, "rng: seed error injected");
                UpdateIrq();
            }
            if(clockErrorArmed && validReads >= clockErrorAt && (cr & CrCed) == 0)
            {
                clockErrorArmed = false;
                cecs = true;
                ceis = true;
                drdy = false;
                this.Log(LogLevel.Info, "rng: clock error injected");
                UpdateIrq();
            }
        }

        private uint NextRandomWord()
        {
            // SplitMix64 step: non-constant, non-repeating deterministic stream.
            prngState += 0x9E3779B97F4A7C15UL;
            var z = prngState;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9UL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBUL;
            z ^= z >> 31;
            return (uint)(z ^ (z >> 32));
        }

        private void UpdateIrq()
        {
            var pending = ((cr & CrIe) != 0) && (drdy || seis || ceis);
            IRQ.Set(pending);
        }

        private const long RegCr = 0x00;
        private const long RegSr = 0x04;
        private const long RegDr = 0x08;

        private const uint CrRngen = 1U << 2;
        private const uint CrIe = 1U << 3;
        private const uint CrCed = 1U << 5;
        private const uint CrValidMask = CrRngen | CrIe | CrCed;

        private const uint SrDrdy = 1U << 0;
        private const uint SrCecs = 1U << 1;
        private const uint SrSecs = 1U << 2;
        private const uint SrCeis = 1U << 5;
        private const uint SrSeis = 1U << 6;

        private readonly IMachine machine;
        private uint cr;
        private bool drdy;
        private bool cecs;
        private bool secs;
        private bool ceis;
        private bool seis;
        private uint currentWord;
        private uint validReads;
        private bool seedErrorArmed;
        private uint seedErrorAt;
        private bool clockErrorArmed;
        private uint clockErrorAt;
        private ulong prngState;
    }
}
