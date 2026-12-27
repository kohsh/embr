//
// Embr RP2350 twin: IO_BANK0, the pins' function selection (storage) and their
// interrupts (RP2350 datasheet, 9.11.1).
//
// INTR0..5 hold four bits a pin: level low, level high, edge low, edge high. The
// levels follow the pin, the edges latch until 1 is written to them. INTS of a core is
// (INTR | INTF) & INTE; output n is core n's IO_IRQ_BANK0. Only the pins that
// EmbrRp2350Sio has (0 to 29) change.
//
using System.Collections.Generic;
using System.Linq;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrRp2350IoBank0 : IDoubleWordPeripheral, INumberedGPIOOutput, IKnownSize
    {
        public EmbrRp2350IoBank0(EmbrRp2350Sio sio)
        {
            this.sio = sio;
            Connections = new Dictionary<int, IGPIO> { { 0, new GPIO() }, { 1, new GPIO() } };
            sio.PinChanged += OnPin;
            Reset();
        }

        public IReadOnlyDictionary<int, IGPIO> Connections { get; }
        public long Size => 0x4000;

        public void Reset()
        {
            lock(sync)
            {
                System.Array.Clear(regs, 0, regs.Length);
                System.Array.Clear(edges, 0, edges.Length);
                for(var pin = 0; pin < Pins; pin++)
                {
                    regs[(pin * 8 + 4) / 4] = 0x1F;   // CTRL.FUNCSEL: none
                }
            }
            Update();
        }

        public uint ReadDoubleWord(long offset)
        {
            var reg = offset & 0xFFF;
            lock(sync)
            {
                if(reg >= Intr && reg < Intr + Bank)
                {
                    return Raw((int)(reg - Intr) / 4);
                }
                for(var core = 0; core < 3; core++)
                {
                    var ints = Proc0Inte + core * ProcStride + 2 * Bank;
                    if(reg >= ints && reg < ints + Bank)
                    {
                        return Status(core, (int)(reg - ints) / 4);
                    }
                }
                return regs[reg / 4];
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            lock(sync)
            {
                var now = Rp2350BusAlias.ApplyWrite(regs[(offset & 0xFFF) / 4], offset, value, out var reg);
                if(reg >= Intr && reg < Intr + Bank)
                {
                    edges[(reg - Intr) / 4] &= ~value;
                }
                else
                {
                    regs[reg / 4] = now;
                }
            }
            Update();
        }

        private void OnPin(int pin, bool level)
        {
            lock(sync)
            {
                edges[pin / 8] |= (level ? EdgeHigh : EdgeLow) << (4 * (pin % 8));
            }
            Update();
        }

        // What ends the chip's DORMANT state: a third set of enables.
        public event System.Action DormantWake;
        public bool CanWake { get { lock(sync) { return regs.Skip((Proc0Inte + 2 * ProcStride) / 4).Take(Bank / 4).Any(r => r != 0); } } }
        public bool IsWaking { get { lock(sync) { return Enumerable.Range(0, Bank / 4).Any(bank => Status(2, bank) != 0); } } }

        private uint Raw(int bank)
        {
            var levels = 0U;
            for(var i = 0; i < 8; i++)
            {
                levels |= (sio.GetPin(bank * 8 + i) ? LevelHigh : LevelLow) << (4 * i);
            }
            return edges[bank] | levels;
        }

        private uint Status(int core, int bank)
        {
            var inte = (Proc0Inte + core * ProcStride) / 4 + bank;
            return (Raw(bank) | regs[inte + Bank / 4]) & regs[inte];
        }

        private void Update()
        {
            for(var core = 0; core < 2; core++)
            {
                var active = false;
                lock(sync)
                {
                    for(var bank = 0; bank < Bank / 4; bank++)
                    {
                        active |= Status(core, bank) != 0;
                    }
                }
                Connections[core].Set(active);
            }
            if(IsWaking)
            {
                DormantWake?.Invoke();
            }
        }

        private const int Pins = 48;
        private const int Bank = 0x18;
        private const int Intr = 0x230, Proc0Inte = 0x248, ProcStride = 0x48;
        private const uint LevelLow = 1, LevelHigh = 2, EdgeLow = 4, EdgeHigh = 8;

        private readonly EmbrRp2350Sio sio;
        private readonly object sync = new object();
        private readonly uint[] regs = new uint[0x400];
        private readonly uint[] edges = new uint[Bank / 4];
    }
}
