//
// EmbrSpiEcho.cs - Echoing/loopback SPI slave twin for Renode.
//
// Returns (byte)(tx ^ xorMask) (default xorMask = 0, matching a physical
// MOSI-to-MISO loopback jumper). Optional CS on IGPIOReceiver pin 0 logs one
// concise summary line per CS-framed transaction so twin.py can inspect what
// crossed the wires.
//
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.SPI;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrSpiEcho : ISPIPeripheral, IGPIOReceiver
    {
        public const int PinCs = 0;

        private readonly byte xorMask;
        private bool csHigh = true;
        private long frameBytes;
        private long frameFfBytes;
        private long totalBytes;
        private long ffBytes;
        private long nonFfBytes;
        private long finishes;

        public EmbrSpiEcho(byte xorMask = 0)
        {
            this.xorMask = xorMask;
        }

        public void Reset()
        {
            csHigh = true;
            frameBytes = 0;
            frameFfBytes = 0;
            totalBytes = 0;
            ffBytes = 0;
            nonFfBytes = 0;
            finishes = 0;
        }

        public void OnGPIO(int number, bool value)
        {
            if (number != PinCs)
            {
                return;
            }
            if (csHigh && !value)
            {
                csHigh = false;
                frameBytes = 0;
                frameFfBytes = 0;
            }
            else if (!csHigh && value)
            {
                csHigh = true;
                if (frameBytes > 0)
                {
                    this.Log(LogLevel.Info, "echo: frame bytes={0} ff={1} total={2} total_ff={3}",
                        frameBytes, frameFfBytes, totalBytes, ffBytes);
                }
            }
        }

        public byte Transmit(byte data)
        {
            frameBytes++;
            totalBytes++;
            if (data == 0xFF)
            {
                frameFfBytes++;
                ffBytes++;
            }
            else
            {
                nonFfBytes++;
            }
            return (byte)(data ^ xorMask);
        }

        public void FinishTransmission()
        {
            finishes++;
        }

        public long GetTotalBytes() => totalBytes;
        public long GetFfBytes() => ffBytes;
        public long GetNonFfBytes() => nonFfBytes;
        public long GetFinishes() => finishes;
    }
}
