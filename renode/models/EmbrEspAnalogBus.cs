//
// Embr ESP32-P4/S3 twin: the registers of the chip's analog blocks (PLLs, bias, ADC),
// which programs reach through a small I2C master ("regi2c") and not by address.
//
// A command names the block (bits 7:0) and its register (15:8), and writes bits 23:16
// if bit 24 is set. It is done at once: Access() gives the command register's new
// value, with the register's content in 23:16 and BUSY (bit 25) clear.
//
using System.Collections.Generic;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrEspAnalogBus
    {
        public uint Access(uint command)
        {
            var key = command & 0xFFFF;
            if((command & Write) != 0)
            {
                stored[key] = (byte)(command >> 16);
            }
            stored.TryGetValue(key, out var data);
            forced.TryGetValue(key, out var force);
            return key | (uint)(data | force) << 16;
        }

        // Register `reg` of `block` reads with the bits of `mask` set.
        public void Force(uint block, uint reg, uint mask)
        {
            forced[(block & 0xFF) | (reg & 0xFF) << 8] = (byte)mask;
        }

        public void Reset()
        {
            stored.Clear();
        }

        private const uint Write = 1U << 24;

        private readonly Dictionary<uint, byte> stored = new Dictionary<uint, byte>();
        private readonly Dictionary<uint, byte> forced = new Dictionary<uint, byte>();
    }
}
