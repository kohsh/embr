//
// Embr STM32F411 and STM32G474 twins: a USART (RM0383 19, RM0440 37) with DMA both ways.
//
// One byte waits in the data register each way. A byte that comes while the last one
// wasn't read is lost and sets ORE; one frame time of silence sets IDLE. On the F4 both
// go away by reading SR and then DR, on the G4 by writing ICR.
//
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class EmbrStm32Uart : EmbrUartLine, IDoubleWordPeripheral, IKnownSize
    {
        // On the F4 the DMA's streams `f4TxStream` and `f4RxStream` serve it on channel 4;
        // on the G4 the two requests go to the DMAMUX.
        public EmbrStm32Uart(IMachine machine, bool f4, uint frequency, EmbrStm32F4Dma f4Dma = null,
            int f4TxStream = -1, int f4RxStream = -1) : base(machine)
        {
            this.f4 = f4;
            this.frequency = frequency;
            this.f4Dma = f4Dma;
            this.f4TxStream = f4TxStream;
            this.f4RxStream = f4RxStream;
            IRQ = new GPIO();
            TxDmaRequest = new GPIO();
            RxDmaRequest = new GPIO();
            Reset();
        }

        public GPIO IRQ { get; }
        public GPIO TxDmaRequest { get; }
        public GPIO RxDmaRequest { get; }
        public long Size => 0x400;

        public override uint BaudRate => brr == 0 ? 115200U : (frequency + brr / 2) / brr;

        public override void Reset()
        {
            base.Reset();
            lock(Sync)
            {
                cr1 = cr2 = cr3 = brr = flags = 0;
                sent = true;
                statusRead = false;
                Update();
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            lock(Sync)
            {
                switch(Register(offset, false))
                {
                case Reg.Status:
                    statusRead = true;
                    return Status() | (f4 ? 0 : (3U << 21)); // TEACK, REACK
                case Reg.Data:
                    var value = Take();
                    if(f4 && statusRead)
                    {
                        flags = 0;
                    }
                    statusRead = false;
                    Update();
                    return value;
                case Reg.Cr1: return cr1;
                case Reg.Cr2: return cr2;
                case Reg.Cr3: return cr3;
                case Reg.Brr: return brr;
                default: return 0;
                }
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            lock(Sync)
            {
                switch(Register(offset, true))
                {
                case Reg.Status:
                    if(f4 && (value & TC) == 0)
                    {
                        sent = false;
                    }
                    break;
                case Reg.Clear:
                    flags &= ~value;
                    if((value & TC) != 0)
                    {
                        sent = false;
                    }
                    break;
                case Reg.SendData:
                    sent = false;
                    Send((byte)value);
                    break;
                case Reg.Cr1:
                    cr1 = value;
                    if((cr1 & Enabled) != 0 && brr == 0)
                    {
                        this.Log(LogLevel.Error, "enabled without a baud rate");
                    }
                    break;
                case Reg.Cr2:
                    cr2 = value;
                    break;
                case Reg.Cr3:
                    cr3 = value;
                    AskForBytes();
                    break;
                case Reg.Brr:
                    if((cr1 & Enabled) != 0 && !f4)
                    {
                        this.Log(LogLevel.Error, "the baud rate can't change while it is enabled");
                        break;
                    }
                    brr = value & 0xFFFF;
                    break;
                }
                Update();
            }
        }

        protected override int RxDepth => 1;
        protected override int TxDepth => 1;
        protected override int QuietBits => 10;

        protected override void ByteCame(bool kept)
        {
            if(!kept)
            {
                flags |= ORE;
            }
            else if((cr3 & DMAR) != 0)
            {
                if(f4)
                {
                    f4Dma?.ServiceChannel(DmaChannel, 0, f4RxStream);
                }
                else
                {
                    RxDmaRequest.Blink();
                }
            }
            Update();
        }

        protected override void ByteWent()
        {
            AskForBytes();
            sent = sent || TxIdle;
            Update();
        }

        protected override void WentQuiet()
        {
            flags |= IDLE;
            Update();
        }

        private void AskForBytes()
        {
            if((cr3 & DMAT) != 0)
            {
                Fill(() =>
                {
                    if(f4)
                    {
                        f4Dma?.ServiceChannel(DmaChannel, 1, f4TxStream);
                    }
                    else
                    {
                        TxDmaRequest.Blink();
                    }
                });
            }
        }

        private uint Status() => flags | (RxCount != 0 ? RXNE : 0) | (TxCount == 0 ? TXE : 0) | (sent ? TC : 0);

        private void Update()
        {
            var status = Status();
            // RXNEIE is also for ORE. With DMA, EIE is.
            var enabled = (cr1 & (IDLE | RXNE | TC | TXE)) | ((cr1 & RXNE) != 0 ? ORE : 0)
                | ((cr3 & (EIE | DMAR)) == (EIE | DMAR) ? ORE : 0);
            IRQ.Set((status & enabled) != 0);
        }

        private Reg Register(long offset, bool write)
        {
            if(f4)
            {
                switch(offset)
                {
                case 0x00: return Reg.Status;
                case 0x04: return write ? Reg.SendData : Reg.Data;
                case 0x08: return Reg.Brr;
                case 0x0C: return Reg.Cr1;
                case 0x10: return Reg.Cr2;
                case 0x14: return Reg.Cr3;
                default: return Reg.None;
                }
            }
            switch(offset)
            {
            case 0x00: return Reg.Cr1;
            case 0x04: return Reg.Cr2;
            case 0x08: return Reg.Cr3;
            case 0x0C: return Reg.Brr;
            case 0x1C: return Reg.Status;
            case 0x20: return Reg.Clear;
            case 0x24: return Reg.Data;
            case 0x28: return Reg.SendData;
            default: return Reg.None;
            }
        }

        private enum Reg { None, Status, Clear, Data, SendData, Cr1, Cr2, Cr3, Brr }

        // The bits of the status, and those of CR1 that enable their interrupts, are the same.
        private const uint ORE = 1U << 3, IDLE = 1U << 4, RXNE = 1U << 5, TC = 1U << 6, TXE = 1U << 7;
        private const uint EIE = 1U << 0, DMAR = 1U << 6, DMAT = 1U << 7;
        private const int DmaChannel = 4; // RM0383, table 27: USART2

        private uint Enabled => f4 ? 1U << 13 : 1U;

        private readonly bool f4;
        private readonly uint frequency;
        private readonly EmbrStm32F4Dma f4Dma;
        private readonly int f4TxStream, f4RxStream;
        private uint cr1, cr2, cr3, brr;
        private uint flags;      // ORE and IDLE
        private bool sent;       // TC
        private bool statusRead; // F4: SR was read, so that DR clears the flags
    }
}
