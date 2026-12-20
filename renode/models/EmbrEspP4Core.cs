//
// Embr ESP32-P4 twin: ESP32-P4 HP core vendor CSRs.
//
// PCCR (0x7E2) counts cycles (one per executed instruction); PCER/PCMR,
// MHCR, MHINT, MEXSTATUS, the hardware-loop and PIE state CSRs, and the
// PMA config/address CSRs (0xBC0-0xBDF) are storage.
//
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.CPU;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrEspP4Core : IDoubleWordPeripheral, IKnownSize
    {
        public EmbrEspP4Core(IMachine machine, RiscV32 cpu)
        {
            this.cpu = cpu;
            cpu.RegisterCSR(0x7E2, () => cpu.ExecutedInstructions - cycleBase, v => cycleBase = cpu.ExecutedInstructions - v, "pccr");
            var storage = new List<ushort> { 0x7C1, 0x7C5, 0x7C6, 0x7C7, 0x7C8, 0x7C9, 0x7CA, 0x7CB, 0x7E0, 0x7E1, 0x7F0, 0x7F1, 0x7F2 };
            for(ushort n = 0xBC0; n < 0xBE0; n++)
            {
                storage.Add(n);
            }
            foreach(var n in storage)
            {
                var csr = n;
                values[csr] = 0;
                cpu.RegisterCSR(csr, () => values[csr], v => values[csr] = v, $"esp_{csr:x3}");
            }
        }

        public long Size => 0x4;

        public uint ReadDoubleWord(long offset)
        {
            return 0;
        }

        public void WriteDoubleWord(long offset, uint value)
        {
        }

        public void Reset()
        {
            cycleBase = cpu.ExecutedInstructions;
            var keys = new List<ushort>(values.Keys);
            foreach(var k in keys)
            {
                values[k] = 0;
            }
        }

        private readonly RiscV32 cpu;
        private readonly Dictionary<ushort, ulong> values = new Dictionary<ushort, ulong>();
        private ulong cycleBase;
    }
}
