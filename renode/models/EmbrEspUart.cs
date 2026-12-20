//
// Embr ESP twins: UART (P4 UART0 at 0x500CA000, S3 0x60000000), enough for
// ESP-IDF's console and an interrupt-driven driver (hal_espidf's uart.c):
//
//  - FIFO (0x00): a write sends the byte at once (the TX FIFO never fills:
//    STATUS.TXFIFO_CNT reads 0); a read takes the oldest received byte.
//  - STATUS (0x1C): RXFIFO_CNT (bits 0..7) is the bytes waiting (at most
//    255); the line-level bits read idle (high).
//  - Interrupts: INT_RAW (0x04) holds latched events plus the levels
//    RXFIFO_FULL (received bytes >= CONF1.RXFIFO_FULL_THRHD), TXFIFO_EMPTY
//    (always: the TX FIFO is empty, below any threshold), RXFIFO_TOUT (bytes
//    waiting while TOUT_CONF.RX_TOUT_EN), and TX_DONE. INT_ST (0x08) is RAW
//    masked by INT_ENA (0x0C); INT_CLR (0x10) clears latched bits (a level
//    still true sets its bit again). IRQ follows INT_ST != 0.
//  - CONF0.RXFIFO_RST (bit 22) drops the received bytes; REG_UPDATE (0x98)
//    reads 0 (the sync registers take effect at once).
//  - Every other register is storage.
//
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.UART;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class EmbrEspUart : UARTBase, IDoubleWordPeripheral, IKnownSize
    {
        // s3: the ESP32-S3 layout (UART0 at 0x60000000): CONF0 RXFIFO_RST bit
        // 17 / TXFIFO_RST 18, CONF1 RXFIFO_FULL_THRHD bits 9:0 and RX_TOUT_EN
        // bit 23, REG_UPDATE is UART_ID (0x80) bit 31.
        public EmbrEspUart(IMachine machine, bool s3 = false) : base(machine)
        {
            this.s3 = s3;
            rxFifoRst = s3 ? 1U << 17 : 1U << 22;
            txFifoRst = s3 ? 1U << 18 : 1U << 23;
            regUpdate = s3 ? 0x80 : 0x98;
            IRQ = new GPIO();
            Reset();
        }

        public GPIO IRQ { get; }

        public long Size => 0x100;

        public override Bits StopBits => Bits.One;

        public override Parity ParityBit => Parity.None;

        public override uint BaudRate => 115200;

        public override void Reset()
        {
            base.Reset();
            Array.Clear(regs, 0, regs.Length);
            // CONF1: RXFIFO_FULL_THRHD 0x60, TXFIFO_EMPTY_THRHD 0x60 (reset values).
            regs[Conf1 / 4] = s3 ? 0x60U | (0x60U << 10) : 0x60U | (0x60U << 8);
            latched = 0;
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
                    TryGetCharacter(out var b);
                    UpdateInterrupts();
                    return b;
                }
            case IntRaw:
                return RawStatus();
            case IntSt:
                return RawStatus() & regs[IntEna / 4];
            case Status:
                // RXFIFO_CNT, then DSRN/CTSN/RXD (13..15) and DTRN/RTSN/TXD
                // (29..31) idle high; TXFIFO_CNT (16..23) is 0.
                return (uint)Math.Min(Count, 0xFF) | (7U << 13) | (7U << 29);
            default:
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
                TransmitCharacter((byte)value);
                latched |= TxDone;
                break;
            case IntRaw:
            case IntSt:
            case Status:
                return;
            case IntClr:
                latched &= ~value;
                break;
            case Conf0:
                regs[offset / 4] = value & ~(rxFifoRst | txFifoRst);
                if((value & rxFifoRst) != 0)
                {
                    ClearBuffer();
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

        protected override void CharWritten()
        {
            UpdateInterrupts();
        }

        protected override void QueueEmptied()
        {
            UpdateInterrupts();
        }

        private uint RawStatus()
        {
            var raw = latched | TxFifoEmpty;
            var fullThreshold = regs[Conf1 / 4] & (s3 ? 0x3FFU : 0xFFU);
            if(Count > 0 && Count >= Math.Max(fullThreshold, 1U))
            {
                raw |= RxFifoFull;
            }
            var toutEnabled = s3 ? (regs[Conf1 / 4] & (1U << 23)) != 0 : (regs[ToutConf / 4] & 1U) != 0;
            if(Count > 0 && toutEnabled)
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

        private const long Fifo = 0x00, IntRaw = 0x04, IntSt = 0x08, IntEna = 0x0C, IntClr = 0x10;
        private const long Status = 0x1C, Conf0 = 0x20, Conf1 = 0x24, ToutConf = 0x64;
        private const uint RxFifoFull = 1U << 0, TxFifoEmpty = 1U << 1, RxFifoTout = 1U << 8, TxDone = 1U << 14;
        private readonly bool s3;
        private readonly uint rxFifoRst, txFifoRst;
        private readonly long regUpdate;
    }
}
