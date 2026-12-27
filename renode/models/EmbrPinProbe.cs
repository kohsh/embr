//
// EmbrPinProbe.cs - A logic analyser's probe: writes every edge of the pins
// wired to it to Renode's log, with the emulated time, for tests to read
// (python/embr/renode/examples.py):
//
//   pin 0 high at 1234 us
//
// Wire a pin with `gpioPortC: 13 -> probe@0`. The probe sits on the bus only so
// that the monitor can name it (sysbus.probe); reading word N gives how many
// edges pin N has had.
//

using System;
using System.Collections.Generic;
using System.Linq;

using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.CPU;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class EmbrPinProbe : IDoubleWordPeripheral, IGPIOReceiver, IKnownSize
    {
        public EmbrPinProbe(IMachine machine)
        {
            this.machine = machine;
        }

        public void OnGPIO(int number, bool value)
        {
            // The first call only tells the level the pin starts at, unless it differs
            // from the low level that a pin has before anything drives it.
            bool before;
            states.TryGetValue(number, out before);
            states[number] = value;
            if(value == before)
            {
                return;
            }
            uint count;
            edges.TryGetValue(number, out count);
            edges[number] = count + 1;
            this.Log(LogLevel.Info, "pin {0} {1} at {2} us, {3} instructions", number, value ? "high" : "low",
                (ulong)machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds, FirstCore()?.ExecutedInstructions ?? 0);
        }

        // Whose instructions tell whether the program slept.
        private BaseCPU FirstCore() => machine.SystemBus.GetCPUs().OfType<BaseCPU>().FirstOrDefault();

        public uint ReadDoubleWord(long offset)
        {
            uint count;
            edges.TryGetValue((int)(offset / 4), out count);
            return count;
        }

        public void WriteDoubleWord(long offset, uint value)
        {
        }

        public void Reset()
        {
        }

        public long Size => 0x100;

        private readonly IMachine machine;
        private readonly Dictionary<int, bool> states = new Dictionary<int, bool>();
        private readonly Dictionary<int, uint> edges = new Dictionary<int, uint>();
    }
}
