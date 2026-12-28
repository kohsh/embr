//
// EmbrIrqSweep.cs - Raises a pin a chosen number of instructions after another one
// went high, one more each time, so that an interrupt comes at every instruction of
// the code between.
//
// Input 0 is the window: the program raises it before the code under test and lowers
// it after. In round n Stimulus goes high n instructions after the window opened, and
// stays so until the next one opens: the program sees from its level whether the edge
// came in time. With Step, n is so many times as much, for a long way. A window that closes first gets none, and the counting starts over for
// the program's next piece of code.
//
// Each round is written to Renode's log:
//
//   window 3 round 17: at 0x08001234
//   window 3 round 52: closed before
//
// The delay is a timer at the CPU's instruction rate. Renode runs a CPU just up to
// the next timer that is due, which makes it exact on the CPU that opened the window.
//
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.CPU;
using Antmicro.Renode.Peripherals.Timers;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrIrqSweep : IDoubleWordPeripheral, IGPIOReceiver, IKnownSize
    {
        public EmbrIrqSweep(IMachine machine)
        {
            this.machine = machine;
            Stimulus = new GPIO();
            delay = new LimitTimer(machine.ClockSource, 1000000UL, this, "delay", 1,
                                   Direction.Ascending, false, WorkMode.OneShot, true);
            delay.LimitReached += Fire;
        }

        public GPIO Stimulus { get; }
        public long Size => 0x100;

        // How many instructions later each round is.
        public uint Step { get; set; } = 1;

        // Whether a reset of the chip leaves the count alone, for code that ends in one.
        public bool OutlivesResets { get; set; }

        public void OnGPIO(int number, bool value)
        {
            if(value == open)
            {
                return;
            }
            ICPU current = null;
            if(value && !machine.SystemBus.TryGetCurrentCPU(out current))
            {
                return;   // The pin's level at reset, not a program
            }
            open = value;
            if(open)
            {
                round++;
                fired = false;
                Stimulus.Set(false);
                cpu = (TranslationCPU)current;
                // So that the timer doesn't count what the CPU has run since it last did this.
                cpu.SyncTime();
                delay.Frequency = cpu.PerformanceInMips * 1000000UL;
                delay.Limit = round * (ulong)Step;
                delay.Value = 0;
                delay.Enabled = true;
                // Out of the code Renode has already set out to run, which ignores the timer.
                cpu.RequestTranslationBlockRestart(true);
                return;
            }
            delay.Enabled = false;
            if(!fired)
            {
                this.Log(LogLevel.Info, "window {0} round {1}: closed before", window, round);
                window++;
                round = 0;
            }
        }

        public void Reset()
        {
            open = fired = false;
            if(!OutlivesResets)
            {
                window = round = 0;
            }
            delay.Reset();
            Stimulus.Set(false);
        }

        public uint ReadDoubleWord(long offset) => 0;

        public void WriteDoubleWord(long offset, uint value)
        {
        }

        private void Fire()
        {
            fired = true;
            this.Log(LogLevel.Info, "window {0} round {1}: at 0x{2:X8}", window, round, cpu.PC.RawValue);
            Stimulus.Set(true);
        }

        private readonly IMachine machine;
        private readonly LimitTimer delay;
        private TranslationCPU cpu;
        private bool open, fired;
        private uint window, round;
    }
}
