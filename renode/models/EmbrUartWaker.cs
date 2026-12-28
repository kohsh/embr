//
// The other end of the wire for the `sleep_uart` example: it wakes the chip with one byte,
// waits, and then says something.
//
// For each byte that the program sends it answers, 50 ms later, first with a byte that only
// the RX pin sees: the clocks stand still, so the UART doesn't. AfterUs later comes the
// message, "message <n>\n", byte by byte.
//
using System.Text;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.UART;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrUartWaker : IPeripheral
    {
        public EmbrUartWaker(IMachine machine, IUART uart)
        {
            this.machine = machine;
            this.uart = uart;
            Rx = new GPIO();
            Rx.Set(true);
            uart.CharReceived += Asked;
        }

        public GPIO Rx { get; }

        // From the byte that wakes to the message.
        public uint AfterUs { get; set; } = 20000;

        public void Reset() => Rx.Set(true);

        private void Asked(byte _)
        {
            Rx.Set(false); // A quiet line is high, also if it was set before it was connected
            Rx.Set(true);
            var text = Encoding.ASCII.GetBytes($"message {++count}\n");
            After(50000, () =>
            {
                this.Log(LogLevel.Info, "wakes it at {0} us", (ulong)machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds);
                Rx.Set(false); // The start bit, and a byte of ones
            });
            After(50000 + BitUs, () => Rx.Set(true));
            for(var i = 0; i < text.Length; i++)
            {
                var value = text[i];
                After(50000 + AfterUs + (uint)i * 10 * BitUs, () => uart.WriteChar(value));
            }
        }

        private void After(uint us, System.Action act) =>
            machine.ScheduleAction(TimeInterval.FromMicroseconds(us), _ => act());

        private const uint BitUs = 9; // 115200 baud

        private readonly IMachine machine;
        private readonly IUART uart;
        private uint count;
    }
}
