//
// Embr STM32F4/STM32G4 twin: SYSCFG, whose EXTICR1..4 select the port that each
// EXTI line 0 to 15 listens to (RM0383 7.2, RM0440 10.2: four bits a line, port A
// is 0, from offset 0x08 in both). The other registers are storage.
//
// Wire port p's pin n to input 16 * p + n, and output n to EXTI line n:
//
//   gpioPortB: [0-15] -> syscfg@[16-31]
//
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class EmbrStm32Syscfg : IDoubleWordPeripheral, IGPIOReceiver, INumberedGPIOOutput, IKnownSize
    {
        public EmbrStm32Syscfg()
        {
            var lines = new Dictionary<int, IGPIO>();
            for(var i = 0; i < Lines; i++)
            {
                lines[i] = new GPIO();
            }
            Connections = lines;
        }

        public IReadOnlyDictionary<int, IGPIO> Connections { get; }
        public long Size => 0x400;

        public void Reset()
        {
            System.Array.Clear(regs, 0, regs.Length);
            for(var line = 0; line < Lines; line++)
            {
                UpdateLine(line);
            }
        }

        public void OnGPIO(int number, bool value)
        {
            pins[number] = value;
            UpdateLine(number % Lines);
        }

        public uint ReadDoubleWord(long offset) => regs[offset / 4];

        public void WriteDoubleWord(long offset, uint value)
        {
            regs[offset / 4] = value;
            if(offset >= Exticr1 && offset < Exticr1 + Lines)
            {
                for(var line = 0; line < 4; line++)
                {
                    UpdateLine((int)(offset - Exticr1) + line);
                }
            }
        }

        private void UpdateLine(int line)
        {
            var port = (regs[(Exticr1 / 4) + (line / 4)] >> (4 * (line % 4))) & 0xF;
            Connections[line].Set(pins[port * Lines + line]);
        }

        private const int Lines = 16;
        private const int Exticr1 = 0x08;
        private readonly uint[] regs = new uint[0x100];
        private readonly bool[] pins = new bool[16 * Lines];
    }
}
