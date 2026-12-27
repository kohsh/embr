//
// Embr ESP32-P4 twin: a register block that stores what firmware writes and forces
// configured bits on reads (status DONE/READY bits the ROM and ESP-IDF poll).
//
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class EmbrEspRegs : IDoubleWordPeripheral, IKnownSize
    {
        public EmbrEspRegs(IMachine machine, long size = 0x1000, bool logAccesses = false)
        {
            this.size = size;
            this.logAccesses = logAccesses;
            storage = new uint[size / 4];
        }

        public long Size => size;

        public void ForceBits(long offset, uint mask)
        {
            forceSet[offset] = (forceSet.TryGetValue(offset, out var m) ? m : 0U) | mask;
        }

        public void MirrorBit(long offset, int srcBit, int dstBit)
        {
            if(!mirrors.TryGetValue(offset, out var l))
            {
                l = new List<(int, int)>();
                mirrors[offset] = l;
            }
            l.Add((srcBit, dstBit));
        }

        public void RandomRegister(long offset)
        {
            randoms.Add(offset);
        }

        public void ClearOnWrite(long offset, uint mask)
        {
            clearOnWrite[offset] = (clearOnWrite.TryGetValue(offset, out var m) ? m : 0U) | mask;
        }

        public void Preset(long offset, uint value)
        {
            storage[offset / 4] = value;
            presets[offset] = value;
        }

        public void Mount(long offset, IDoubleWordPeripheral child)
        {
            if(child != null)
            {
                mounts.Add((offset, offset + ((child as IKnownSize)?.Size ?? 0x100), child));
            }
        }

        public virtual uint ReadDoubleWord(long offset)
        {
            foreach(var (start, end, child) in mounts)
            {
                if(offset >= start && offset < end)
                {
                    return child.ReadDoubleWord(offset - start);
                }
            }
            uint v = randoms.Contains(offset) ? (uint)random.Next() ^ ((uint)random.Next() << 16) : storage[offset / 4];
            if(forceSet.TryGetValue(offset, out var m))
            {
                v |= m;
            }
            if(mirrors.TryGetValue(offset, out var ml))
            {
                foreach(var (src, dst) in ml)
                {
                    v = (v & ~(1U << dst)) | (((v >> src) & 1U) << dst);
                }
            }
            if(logAccesses)
            {
                this.Log(LogLevel.Info, "read 0x{0:X3} -> 0x{1:X8}", offset, v);
            }
            return v;
        }

        public virtual void WriteDoubleWord(long offset, uint value)
        {
            foreach(var (start, end, child) in mounts)
            {
                if(offset >= start && offset < end)
                {
                    child.WriteDoubleWord(offset - start, value);
                    return;
                }
            }
            if(clearOnWrite.TryGetValue(offset, out var m))
            {
                value &= ~m;
            }
            storage[offset / 4] = value;
            OnWrite(offset, value);
            if(logAccesses)
            {
                this.Log(LogLevel.Info, "write 0x{0:X3} <- 0x{1:X8}", offset, value);
            }
        }

        public virtual void Reset()
        {
            for(var i = 0; i < storage.Length; i++)
            {
                storage[i] = 0;
            }
            foreach(var p in presets)
            {
                storage[p.Key / 4] = p.Value;
            }
        }

        protected virtual void OnWrite(long offset, uint value)
        {
        }

        protected void Poke(long offset, uint value)
        {
            storage[offset / 4] = value;
        }

        // What is stored, as the hardware beside it sees it.
        public uint Peek(long offset)
        {
            return storage[offset / 4];
        }

        private readonly long size;
        private readonly bool logAccesses;
        private readonly uint[] storage;
        private readonly Dictionary<long, uint> forceSet = new Dictionary<long, uint>();
        private readonly Dictionary<long, uint> clearOnWrite = new Dictionary<long, uint>();
        private readonly List<(long start, long end, IDoubleWordPeripheral child)> mounts =
            new List<(long, long, IDoubleWordPeripheral)>();
        private readonly Dictionary<long, List<(int, int)>> mirrors = new Dictionary<long, List<(int, int)>>();
        private readonly HashSet<long> randoms = new HashSet<long>();
        private readonly System.Random random = new System.Random(0x5EED);
        private readonly Dictionary<long, uint> presets = new Dictionary<long, uint>();
    }
}
