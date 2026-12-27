//
// Embr ESP twins: UART (P4 UART0 0x500CA000 / UART1 0x500CB000; S3 UART0
// 0x60000000 / UART1 0x60010000), supporting ESP-IDF's console, byte-mode
// interrupts, and 128-byte FIFOs each way with their thresholds, overrun
// (RXFIFO_OVF), receive timeout (RXFIFO_TOUT) and the baud rate from CLKDIV.
//
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.UART;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class EmbrEspUart : EmbrUartLine, IDoubleWordPeripheral, IKnownSize
    {
        // `unit` and `clocks`: only on the P4, whose clocks are in HP_SYS_CLKRST.
        public EmbrEspUart(IMachine machine, bool s3 = false, EmbrEspRegs clocks = null, int unit = 0) : base(machine)
        {
            this.s3 = s3;
            this.clocks = clocks;
            this.unit = unit;
            rxFifoRst = s3 ? 1U << 17 : 1U << 22;
            txFifoRst = s3 ? 1U << 18 : 1U << 23;
            regUpdate = s3 ? 0x80 : 0x98;
            fsmStatus = s3 ? 0x6C : 0x70;
            IRQ = new GPIO();
            Reset();
        }

        public GPIO IRQ { get; }

        public long Size => 0x100;

        public override uint BaudRate
        {
            get
            {
                var divInt = regs[ClkDiv / 4] & 0xFFFU;
                if(divInt == 0U)
                {
                    return 115200U;
                }
                var divFrag = (regs[ClkDiv / 4] >> 20) & 0xFU;
                uint sclk;
                if(s3)
                {
                    // CLK_CONF: XTAL or APB.
                    sclk = ((regs[0x78 / 4] >> 20) & 3U) == 3U ? 40000000U : 80000000U;
                }
                else
                {
                    // PERI_CLK_CTRL110 on: the source in one register, XTAL or PLL_F80M, and
                    // a divider before the UART's own in the next.
                    var source = (clocks.Peek(0x68 + 4 * unit) >> 24) & 3U;
                    sclk = (source == 0 ? 40000000U : 80000000U) / ((clocks.Peek(0x6C + 4 * unit) & 0xFFU) + 1U);
                }
                double denom = divInt + (divFrag / 16.0);
                return (uint)Math.Max(300.0, Math.Round(sclk / denom));
            }
        }

        public override void Reset()
        {
            base.Reset();
            Array.Clear(regs, 0, regs.Length);
            // CONF1: RXFIFO_FULL_THRHD 0x60, TXFIFO_EMPTY_THRHD 0x60 (reset values).
            regs[Conf1 / 4] = s3 ? 0x60U | (0x60U << 10) : 0x60U | (0x60U << 8);
            latched = 0;
            toutFired = false;
            UpdateInterrupts();
        }

        public uint ReadDoubleWord(long offset)
        {
            offset &= ~3L;
            if(offset < 0 || offset >= Size)
            {
                return 0;
            }
            switch(offset)
            {
            case Fifo:
                {
                    var b = Take();
                    if(RxCount == 0)
                    {
                        toutFired = false;
                        StopQuiet();
                    }
                    UpdateInterrupts();
                    return b;
                }
            case IntRaw:
                return RawStatus();
            case IntSt:
                return RawStatus() & regs[IntEna / 4];
            case Status:
                // RXFIFO_CNT, then DSRN/CTSN/RXD (13..15) and DTRN/RTSN/TXD
                // (29..31) idle high; TXFIFO_CNT (16..23).
                return (uint)RxCount | (7U << 13) | ((uint)TxCount << 16) | (7U << 29);
            default:
                if(offset == fsmStatus)
                {
                    return TxIdle ? 0 : 1U << 4; // ST_UTX_OUT
                }
                if(offset == regUpdate)
                {
                    return s3 ? regs[offset / 4] & ~(1U << 31) : 0;
                }
                return regs[offset / 4];
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            offset &= ~3L;
            if(offset < 0 || offset >= Size)
            {
                return;
            }
            switch(offset)
            {
            case Fifo:
                Send((byte)value);
                break;
            case IntRaw:
            case IntSt:
            case Status:
                return;
            case IntClr:
                latched &= ~value;
                if((value & RxFifoTout) != 0)
                {
                    toutFired = false;
                }
                break;
            case Conf0:
                regs[offset / 4] = value & ~(rxFifoRst | txFifoRst);
                if((value & rxFifoRst) != 0)
                {
                    DropReceived();
                    toutFired = false;
                    StopQuiet();
                }
                break;
            default:
                if(offset == regUpdate && !s3)
                {
                    return;
                }
                regs[offset / 4] = offset == regUpdate ? value & ~(1U << 31) : value;
                break;
            }
            UpdateInterrupts();
        }

        protected override int RxDepth => 128;
        protected override int TxDepth => 128;
        protected override int QuietBits => 10 * (int)ToutChars();

        protected override void ByteCame(bool kept)
        {
            if(!kept)
            {
                latched |= RxFifoOvf;
            }
            toutFired = false;
            UpdateInterrupts();
        }

        protected override void ByteWent()
        {
            if(TxIdle)
            {
                latched |= TxDone;
            }
            UpdateInterrupts();
        }

        protected override void WentQuiet()
        {
            toutFired = RxCount > 0;
            UpdateInterrupts();
        }

        private bool IsToutEnabled()
        {
            return s3 ? (regs[Conf1 / 4] & (1U << 21)) != 0 || (regs[Conf1 / 4] & (1U << 23)) != 0
                      : (regs[ToutConf / 4] & 1U) != 0;
        }

        private uint ToutChars()
        {
            uint thr = s3 ? ((regs[MemConf / 4] >> 17) & 0x3FFU)
                          : ((regs[ToutConf / 4] >> 4) & 0x3FFU);
            return Math.Max(2U, thr);
        }

        private uint RawStatus()
        {
            var raw = latched;
            var fullThreshold = regs[Conf1 / 4] & (s3 ? 0x3FFU : 0xFFU);
            var emptyThreshold = s3 ? (regs[Conf1 / 4] >> 10) & 0x3FFU : (regs[Conf1 / 4] >> 8) & 0xFFU;
            if(TxCount < Math.Max(emptyThreshold, 1U))
            {
                raw |= TxFifoEmpty;
            }
            if(RxCount > 0 && RxCount >= Math.Max(fullThreshold, 1U))
            {
                raw |= RxFifoFull;
            }
            if(RxCount > 0 && IsToutEnabled() && toutFired)
            {
                raw |= RxFifoTout;
            }
            return raw;
        }

        private void UpdateInterrupts()
        {
            IRQ.Set((RawStatus() & regs[IntEna / 4]) != 0);
        }

        private readonly uint[] regs = new uint[0x100 / 4];
        private uint latched;
        private bool toutFired;

        private const long Fifo = 0x00, IntRaw = 0x04, IntSt = 0x08, IntEna = 0x0C, IntClr = 0x10, ClkDiv = 0x14;
        private const long Status = 0x1C, Conf0 = 0x20, Conf1 = 0x24, MemConf = 0x60, ToutConf = 0x64;
        private const uint RxFifoFull = 1U << 0, TxFifoEmpty = 1U << 1, RxFifoOvf = 1U << 4, RxFifoTout = 1U << 8, TxDone = 1U << 14;
        private readonly bool s3;
        private readonly EmbrEspRegs clocks;
        private readonly int unit;
        private readonly uint rxFifoRst, txFifoRst;
        private readonly long regUpdate, fsmStatus;
    }
}
