//
// Embr RP2350 twin: the push and pop instructions of RISC-V's Zcmp extension, which
// the Hazard3 cores have and Renode doesn't (RISC-V "Zc" specification, chapter Zcmp;
// 32-bit registers). The Pico SDK's shared interrupt handlers use them.
//
//   101 11ff0 rlist spimm 10    ff: 00 cm.push, 01 cm.pop, 10 cm.popretz, 11 cm.popret
//
// rlist 4 to 14 is ra and that many less four of s0 to s9, 15 is ra and s0 to s11. Not
// modelled: cm.mva01s, cm.mvsa01, and Zcmt.
//
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.CPU;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public static class EmbrHazard3Zcmp
    {
        public static void Install(IMachine machine, RiscV32 cpu)
        {
            cpu.InstallCustomInstruction("10111000xxxxxx10", op => Push(machine, cpu, (uint)op), "cm.push");
            cpu.InstallCustomInstruction("10111010xxxxxx10", op => Pop(machine, cpu, (uint)op), "cm.pop");
            cpu.InstallCustomInstruction("10111100xxxxxx10", op =>
            {
                Pop(machine, cpu, (uint)op);
                Set(cpu, A0, 0);
                cpu.PC = Get(cpu, Ra);
            }, "cm.popretz");
            cpu.InstallCustomInstruction("10111110xxxxxx10", op =>
            {
                Pop(machine, cpu, (uint)op);
                cpu.PC = Get(cpu, Ra);
            }, "cm.popret");
        }

        private static void Push(IMachine machine, RiscV32 cpu, uint op)
        {
            var sp = Get(cpu, Sp);
            var at = sp;
            foreach(var register in Registers(op))
            {
                at -= 4;
                machine.SystemBus.WriteDoubleWord(at, Get(cpu, register));
            }
            Set(cpu, Sp, sp - Frame(op));
        }

        private static void Pop(IMachine machine, RiscV32 cpu, uint op)
        {
            var sp = Get(cpu, Sp) + Frame(op);
            var at = sp;
            foreach(var register in Registers(op))
            {
                at -= 4;
                Set(cpu, register, machine.SystemBus.ReadDoubleWord(at));
            }
            Set(cpu, Sp, sp);
        }

        // From the top of the frame down: the last saved register first, ra last.
        private static IEnumerable<int> Registers(uint op)
        {
            var list = (int)(op >> 4) & 0xF;
            var saved = list == 15 ? 12 : list - 4;
            for(var s = saved - 1; s >= 0; s--)
            {
                yield return s < 2 ? 8 + s : 16 + s;   // s0, s1 are x8, x9; s2 on are x18 on
            }
            yield return Ra;
        }

        // The registers' size rounded up to 16 bytes, and up to three times 16 more.
        private static uint Frame(uint op)
        {
            var list = (op >> 4) & 0xF;
            var count = list == 15 ? 13U : list - 3;
            return ((count * 4 + 15) & ~15U) + ((op >> 2) & 3) * 16;
        }

        private static uint Get(RiscV32 cpu, int register) => (uint)cpu.GetRegister(register).RawValue;

        private static void Set(RiscV32 cpu, int register, uint value) => cpu.SetRegister(register, RegisterValue.Create(value, 32));

        private const int Ra = 1, Sp = 2, A0 = 10;
    }
}
