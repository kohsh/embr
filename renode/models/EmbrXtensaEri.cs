//
// Embr Xtensa twin helper: the RER / WER instructions (read / write an
// External Register Interface register), which Renode's Xtensa core does not
// implement (it aborts the machine when one runs).
//
// ESP-IDF runs RER to ask whether a debugger is attached (the debug status
// register), in the bootloader's image loader, the app's start-up and its
// panic handler, and the ROM's fatal-exception handler. Where an instruction
// sits changes with every build, so the helper scans the code that will run
// (the ROM and each ESP image in flash: the 2nd-stage bootloader and every
// app partition, at each segment's run address) for the RER / WER encodings
// and hooks each match. A hook emulates the instruction against a small ERI
// register store (reads of a register never written return 0: no debugger,
// no trace) and steps over it. A match inside data is harmless: its hook only
// runs if execution reaches that address, where the bytes are that
// instruction; a hook whose bytes have since changed does nothing.
//
using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.CPU;
using Antmicro.Renode.Peripherals.Miscellaneous;

namespace Antmicro.Renode.Peripherals.CPU
{
    public class EmbrXtensaEri
    {
        public EmbrXtensaEri(IMachine machine, IEnumerable<Xtensa> cpus)
        {
            sysbus = machine.SystemBus;
            this.cpus = new List<Xtensa>(cpus);
            hook = Emulate;
        }

        // Hooks every RER / WER encoding in [start, start + length) of the
        // system bus.
        public int ScanBus(ulong start, long length)
        {
            var bytes = new byte[length];
            for(long i = 0; i < length; i++)
            {
                bytes[i] = sysbus.ReadByte(start + (ulong)i);
            }
            return Scan(start, bytes);
        }

        // Hooks every RER / WER encoding in the ESP images of `flash`: the
        // image at `bootloaderOffset` and every app partition of the table at
        // `partitionTable`.
        public int ScanEspFlash(EmbrEspSpiFlash flash, long bootloaderOffset, long partitionTable)
        {
            var found = ScanEspImage(flash, bootloaderOffset);
            for(var e = 0; e < 95; e++)
            {
                var entry = partitionTable + 32 * e;
                if(flash.ReadFlashByte(entry) != 0xAA || flash.ReadFlashByte(entry + 1) != 0x50)
                {
                    break;
                }
                if(flash.ReadFlashByte(entry + 2) == 0x00)   // type app
                {
                    found += ScanEspImage(flash, Word(flash, entry + 4));
                }
            }
            return found;
        }

        public void Clear()
        {
            foreach(var addr in hooked)
            {
                foreach(var cpu in cpus)
                {
                    cpu.RemoveHook(addr, hook);
                }
            }
            hooked.Clear();
            foreach(var addr in disarmed)
            {
                foreach(var cpu in cpus)
                {
                    cpu.RemoveHook(addr, hook);
                }
            }
            disarmed.Clear();
        }

        // Hooks again every site a mismatch disarmed: call when other code
        // may now run at those addresses (the app, after the 2nd-stage
        // bootloader).
        public void Rearm()
        {
            foreach(var addr in disarmed)
            {
                if(hooked.Add(addr))
                {
                    foreach(var cpu in cpus)
                    {
                        cpu.AddHook(addr, hook);
                    }
                }
            }
            disarmed.Clear();
        }

        public void ResetRegisters()
        {
            eri.Clear();
        }

        private int ScanEspImage(EmbrEspSpiFlash flash, long offset)
        {
            if(flash.ReadFlashByte(offset) != 0xE9)
            {
                return 0;
            }
            var segments = flash.ReadFlashByte(offset + 1);
            var at = offset + 24;   // image header + extended header
            var found = 0;
            for(var s = 0; s < segments && s < 16; s++)
            {
                var loadAddr = Word(flash, at);
                var length = Word(flash, at + 4);
                if(length > 0x1000000)
                {
                    break;   // not an image after all
                }
                var data = new byte[length];
                for(long i = 0; i < length; i++)
                {
                    data[i] = flash.ReadFlashByte(at + 8 + i);
                }
                found += Scan(loadAddr, data);
                at += 8 + length;
            }
            return found;
        }

        private int Scan(ulong start, byte[] bytes)
        {
            var found = 0;
            for(var i = 0; i + 2 < bytes.Length; i++)
            {
                if(Decode(bytes[i], bytes[i + 1], bytes[i + 2], out _, out _, out _))
                {
                    var addr = start + (ulong)i;
                    if(hooked.Add(addr))
                    {
                        foreach(var cpu in cpus)
                        {
                            cpu.AddHook(addr, hook);
                        }
                        found++;
                    }
                }
            }
            return found;
        }

        // RER at, as: 0x4060_t0 | s<<8;  WER at, as: 0x4070_t0 | s<<8.
        private static bool Decode(byte b0, byte b1, byte b2, out bool write, out int t, out int s)
        {
            write = (b1 & 0xF0) == 0x70;
            t = b0 >> 4;
            s = b1 & 0x0F;
            return b2 == 0x40 && (b0 & 0x0F) == 0 && ((b1 & 0xF0) == 0x60 || write);
        }

        private void Emulate(ICpuSupportingGdb cpu, ulong pc)
        {
            if(!Decode(sysbus.ReadByte(pc), sysbus.ReadByte(pc + 1), sysbus.ReadByte(pc + 2), out var write, out var t, out var s))
            {
                // Another image's site, or the code here has changed: let the
                // core run it, and drop the hook, which would otherwise cost a
                // call (and a translation-block break) on every pass of a hot
                // loop that happens to sit at a stale site.
                Disarm(pc);
                return;
            }
            var x = (Xtensa)cpu;
            var reg = (uint)x.GetRegister(A0 + s).RawValue;
            if(write)
            {
                eri[reg] = (uint)x.GetRegister(A0 + t).RawValue;
            }
            else
            {
                x.SetRegister(A0 + t, RegisterValue.Create(eri.TryGetValue(reg, out var v) ? v : 0, 32));
            }
            x.PC = RegisterValue.Create(pc + 3, 32);
        }

        private void Disarm(ulong pc)
        {
            if(!hooked.Remove(pc))
            {
                return;
            }
            disarmed.Add(pc);
            foreach(var c in cpus)
            {
                c.RemoveHook(pc, hook);
            }
        }

        private static uint Word(EmbrEspSpiFlash flash, long at) =>
            (uint)(flash.ReadFlashByte(at) | flash.ReadFlashByte(at + 1) << 8 | flash.ReadFlashByte(at + 2) << 16 | flash.ReadFlashByte(at + 3) << 24);

        // Renode's Xtensa register index of a0 (the window-relative a0..a15).
        private const int A0 = 89;

        private readonly IBusController sysbus;
        private readonly List<Xtensa> cpus;
        private readonly CpuAddressHook hook;
        private readonly HashSet<ulong> hooked = new HashSet<ulong>();
        private readonly HashSet<ulong> disarmed = new HashSet<ulong>();
        private readonly Dictionary<uint, uint> eri = new Dictionary<uint, uint>();
    }
}
