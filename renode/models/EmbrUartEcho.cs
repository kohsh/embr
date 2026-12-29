//
// EmbrUartEcho.cs - A UART that sends each byte it takes straight back, in the
// same time step: the other end for EmbrUartSocket's check
// (python/embr/renode/uart_socket.py). Register it with `@ none`.
//
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.UART;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrUartEcho : UARTBase
    {
        public EmbrUartEcho(IMachine machine) : base(machine)
        {
        }

        public override uint BaudRate => 115200;
        public override Bits StopBits => Bits.One;
        public override Parity ParityBit => Parity.None;

        // How many bytes it took.
        public long Taken { get; private set; }

        public override void WriteChar(byte value)
        {
            ++Taken;
            TransmitCharacter(value);
        }

        protected override void CharWritten()
        {
        }

        protected override void QueueEmptied()
        {
        }
    }
}
