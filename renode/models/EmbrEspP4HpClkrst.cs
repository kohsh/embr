//
// Embr ESP32-P4 twin: ESP32-P4 HP_SYS_CLKRST: releases HP core 1 from reset into the ROM
// when RST_EN_CORE1_GLOBAL clears with its CPU clock enabled.
//
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.CPU;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrEspP4HpClkrst : EmbrEspRegs
    {
        public EmbrEspP4HpClkrst(IMachine machine, RiscV32 core1, ulong romReset = 0x4FC00000) : base(machine, 0x1000)
        {
            this.machine = machine;
            this.core1 = core1;
            this.romReset = romReset;
            Preset(SocClkCtrl0, 0x0000000DU);   // core 0 clocks on, core 1 CPU clock off
            Preset(HpRstEn0, CoreOneGlobal);    // core 1 held in reset
        }

        public override void Reset()
        {
            base.Reset();
            core1Running = false;
            core1.IsHalted = true;
        }

        protected override void OnWrite(long offset, uint value)
        {
            if(offset != HpRstEn0 && offset != SocClkCtrl0)
            {
                return;
            }
            var released = (Peek(HpRstEn0) & CoreOneGlobal) == 0;
            var clocked = (Peek(SocClkCtrl0) & CoreOneCpuClk) != 0;
            if(released && clocked && !core1Running)
            {
                core1Running = true;
                core1.PC = romReset;
                EmbrEspSleep.Unhalt(machine, core1);
                this.Log(LogLevel.Info, "HP core 1 released from reset");
            }
            else if(!released && core1Running)
            {
                core1Running = false;
                core1.IsHalted = true;
                this.Log(LogLevel.Info, "HP core 1 held in reset");
            }
        }

        private const long SocClkCtrl0 = 0x14;
        private const long HpRstEn0 = 0xC0;
        private const uint CoreOneCpuClk = 1U << 4;
        private const uint CoreOneGlobal = 1U << 8;

        private readonly IMachine machine;
        private readonly RiscV32 core1;
        private readonly ulong romReset;
        private bool core1Running;
    }
}
