//
// EmbrRp2350Trng.cs - RP2350 hardware TRNG twin (RP2350 Datasheet §12.12).
//
// Models the Arm TrustZone TRNG at 0x400F0000 (offsets 0x100..0x1BC):
//   - SAMPLE_CNT1 < 17 is refused (logs an error, never sets EHR_VALID);
//   - reading EHR_DATA0..5 when TRNG_VALID == 0 logs an error and returns 0;
//   - reading EHR_DATA5 clears TRNG_VALID and starts the next 192-bit block;
//   - InjectErrorAfter(blocks, mask) injects AUTOCORR_ERR / CRNGT_ERR / VN_ERR
//     requiring SW_RESET + ICR clear + RND_SOURCE_ENABLE to recover.
//

using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrRp2350Trng : IDoubleWordPeripheral, IKnownSize
    {
        public EmbrRp2350Trng(IMachine machine)
        {
            this.machine = machine;
            IRQ = new GPIO();
            Reset();
        }

        public GPIO IRQ { get; }
        public long Size => 0x1000;

        public void InjectErrorAfter(uint blocks, uint errorMask = IsrAutocorrErr)
        {
            errorArmed = true;
            errorAtBlock = validBlocks + blocks;
            errorBitsToInject = errorMask & IsrErrMask;
            if(errorBitsToInject == 0)
            {
                errorBitsToInject = IsrAutocorrErr;
            }
        }

        public void Reset()
        {
            imr = 0xFU;
            isr = 0U;
            config = 0U;
            debugControl = 0U;
            rndSrcEnable = false;
            sampleCnt1 = 0xFFFFU;
            ehrValid = false;
            lockedByAutocorr = false;
            validBlocks = 0U;
            errorArmed = false;
            errorBitsToInject = IsrAutocorrErr;
            prngState = 0xD1B54A32D192ED03UL;
            for(var i = 0; i < 6; i++)
            {
                ehrData[i] = 0U;
            }
            UpdateIrq();
        }

        public uint ReadDoubleWord(long offset)
        {
            switch(offset)
            {
            case RegImr:
                return imr;
            case RegIsr:
                MaybeProduceBlock();
                return isr;
            case RegIcr:
                return 0U;
            case RegConfig:
                return config;
            case RegValid:
                MaybeProduceBlock();
                return ehrValid ? 1U : 0U;
            case RegEhrData0:
            case RegEhrData0 + 4:
            case RegEhrData0 + 8:
            case RegEhrData0 + 12:
            case RegEhrData0 + 16:
            case RegEhrData0 + 20:
                if(!rndSrcEnable || !ehrValid)
                {
                    this.Log(LogLevel.Error, "EHR_DATA read while TRNG_VALID=0 or RND_SOURCE_ENABLE=0 (RP2350 §12.12.7)");
                    return 0U;
                }
                var idx = (int)((offset - RegEhrData0) / 4);
                var word = ehrData[idx];
                if(idx == 5)
                {
                    // Reading EHR_DATA5 clears TRNG_VALID and starts the next collection.
                    ehrValid = false;
                    isr &= ~IsrEhrValid;
                    validBlocks++;
                    UpdateIrq();
                }
                return word;
            case RegRndSrcEnable:
                return rndSrcEnable ? 1U : 0U;
            case RegSampleCnt1:
                return sampleCnt1;
            case RegDebugControl:
                return debugControl;
            case RegBusy:
                return 0U;
            default:
                return 0U;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            switch(offset)
            {
            case RegImr:
                imr = value & 0xFU;
                UpdateIrq();
                break;
            case RegIcr:
                isr &= ~(value & 0xFU);
                UpdateIrq();
                break;
            case RegConfig:
                config = value & 0x3U;
                break;
            case RegRndSrcEnable:
                rndSrcEnable = (value & 1U) != 0;
                if(!rndSrcEnable)
                {
                    ehrValid = false;
                }
                else if(wasErrorRecovering && !lockedByAutocorr && (isr & IsrErrMask) == 0)
                {
                    wasErrorRecovering = false;
                    this.Log(LogLevel.Info, "trng: health error recovered");
                }
                break;
            case RegSampleCnt1:
                sampleCnt1 = value;
                if(sampleCnt1 < 17U)
                {
                    this.Log(LogLevel.Error, "TRNG SAMPLE_CNT1={0} < 17 is forbidden (RP2350 §12.12.2)", sampleCnt1);
                }
                break;
            case RegDebugControl:
                debugControl = value & 0xEU;
                if(debugControl != 0)
                {
                    this.Log(LogLevel.Warning, "TRNG_DEBUG_CONTROL=0x{0:X} bypasses hardware tests", debugControl);
                }
                break;
            case RegSwReset:
                if((value & 1U) != 0)
                {
                    if(lockedByAutocorr || (isr & IsrErrMask) != 0)
                    {
                        wasErrorRecovering = true;
                    }
                    lockedByAutocorr = false;
                    ehrValid = false;
                    isr = 0U;
                    rndSrcEnable = false;
                    sampleCnt1 = 0xFFFFU;
                    UpdateIrq();
                }
                break;
            case RegRstBitsCnt:
                if((value & 1U) != 0)
                {
                    ehrValid = false;
                }
                break;
            }
        }

        private void MaybeProduceBlock()
        {
            if(!rndSrcEnable || ehrValid || lockedByAutocorr || (isr & IsrErrMask) != 0)
            {
                return;
            }
            if(sampleCnt1 < 17U)
            {
                return;
            }
            if(errorArmed && validBlocks >= errorAtBlock)
            {
                errorArmed = false;
                isr |= errorBitsToInject;
                if((errorBitsToInject & IsrAutocorrErr) != 0)
                {
                    lockedByAutocorr = true;
                }
                this.Log(LogLevel.Info, "trng: health error 0x{0:X} injected", errorBitsToInject);
                UpdateIrq();
                return;
            }
            for(var i = 0; i < 6; i++)
            {
                ehrData[i] = NextRandomWord();
            }
            ehrValid = true;
            isr |= IsrEhrValid;
            UpdateIrq();
        }

        private uint NextRandomWord()
        {
            prngState += 0x9E3779B97F4A7C15UL;
            var z = prngState;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9UL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBUL;
            z ^= z >> 31;
            return (uint)(z ^ (z >> 32));
        }

        private void UpdateIrq()
        {
            IRQ.Set((isr & ~imr) != 0);
        }

        private const long RegImr = 0x100;
        private const long RegIsr = 0x104;
        private const long RegIcr = 0x108;
        private const long RegConfig = 0x10C;
        private const long RegValid = 0x110;
        private const long RegEhrData0 = 0x114;
        private const long RegRndSrcEnable = 0x12C;
        private const long RegSampleCnt1 = 0x130;
        private const long RegDebugControl = 0x138;
        private const long RegSwReset = 0x140;
        private const long RegBusy = 0x1B8;
        private const long RegRstBitsCnt = 0x1BC;

        private const uint IsrEhrValid = 1U << 0;
        private const uint IsrAutocorrErr = 1U << 1;
        private const uint IsrCrngtErr = 1U << 2;
        private const uint IsrVnErr = 1U << 3;
        private const uint IsrErrMask = IsrAutocorrErr | IsrCrngtErr | IsrVnErr;

        private readonly IMachine machine;
        private readonly uint[] ehrData = new uint[6];
        private uint imr;
        private uint isr;
        private uint config;
        private uint debugControl;
        private bool rndSrcEnable;
        private uint sampleCnt1;
        private bool ehrValid;
        private bool lockedByAutocorr;
        private bool wasErrorRecovering;
        private uint validBlocks;
        private bool errorArmed;
        private uint errorAtBlock;
        private uint errorBitsToInject;
        private ulong prngState;
    }
}
