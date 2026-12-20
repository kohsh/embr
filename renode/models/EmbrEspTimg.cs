//
// Embr ESP32-P4 twin: ESP32 timer group: RTC slow-clock calibration against XTAL.
//
using Antmicro.Renode.Core;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrEspTimg : EmbrEspRegs
    {
        public EmbrEspTimg(IMachine machine, uint xtalHz = 40000000, uint slowHz = 136000) : base(machine, 0x1000)
        {
            this.xtalHz = xtalHz;
            this.slowHz = slowHz;
            ForceBits(RtcCaliCfg, CaliRdy);
        }

        protected override void OnWrite(long offset, uint value)
        {
            if(offset == RtcCaliCfg && (value & CaliStart) != 0)
            {
                var max = (value >> 16) & 0x7FFF;
                var cycles = (ulong)max * xtalHz / slowHz;
                Poke(RtcCaliCfg1, (uint)((cycles & 0x1FFFFFF) << 7));
            }
        }

        private const long RtcCaliCfg = 0x68;
        private const long RtcCaliCfg1 = 0x6C;
        private const uint CaliRdy = 1U << 15;
        private const uint CaliStart = 1U << 31;
        private readonly uint xtalHz;
        private readonly uint slowHz;
    }
}
