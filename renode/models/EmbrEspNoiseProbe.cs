//
// EmbrEspNoiseProbe.cs - Watches whether an ESP32's random numbers are random: its
// generator (WDEV_RND_REG) is only while something feeds it noise, which without a
// radio is the ADC, sampling by its own timer (TRM, "Random Number Generator").
//
// Counts the reads while the ADC's timer runs, and writes each such time to the log:
//
//   noise 3: 42 reads
//
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrEspNoiseProbe : IDoubleWordPeripheral, IKnownSize
    {
        public EmbrEspNoiseProbe(IMachine machine, IBusPeripheral adc, long timerRegister, IBusPeripheral random, long randomRegister)
        {
            machine.SystemBus.SetHookBeforePeripheralWrite<uint>(adc, (value, offset) =>
            {
                if(offset == timerRegister)
                {
                    Noise((value & TimerEnable) != 0);
                }
                return value;
            });
            machine.SystemBus.SetHookAfterPeripheralRead<uint>(random, (value, offset) =>
            {
                if(offset == randomRegister && on)
                {
                    reads++;
                }
                return value;
            });
        }

        public long Size => 0x100;

        public void Reset()
        {
        }

        public uint ReadDoubleWord(long offset) => 0;

        public void WriteDoubleWord(long offset, uint value)
        {
        }

        // ESP-IDF doesn't turn the ADC off again on the ESP32-P4, but sets the timer anew
        // for each use: that ends a time too.
        private void Noise(bool now)
        {
            if(on && (!now || reads > 0))
            {
                this.Log(LogLevel.Info, "noise {0}: {1} reads", times++, reads);
                reads = 0;
            }
            on = now;
        }

        private const uint TimerEnable = 1U << 24;   // (APB_SAR)ADC_CTRL2: TIMER_EN

        private bool on;
        private uint reads, times;
    }
}
