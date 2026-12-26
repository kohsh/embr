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

        public void InjectRandomStuck(long offset, uint afterReads, uint stuckReads, uint stuckValue = 0xA5A5A5A5U)
        {
            randomStuck[offset] = new RandomStuckState
            {
                AfterReads = afterReads,
                StuckRemaining = stuckReads,
                StuckValue = stuckValue,
            };
        }

        public void ClearRandomStuck(long offset)
        {
            if(randomStuck.Remove(offset))
            {
                this.Log(LogLevel.Info, "rng: stuck fault recovered");
            }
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

        public virtual uint ReadDoubleWord(long offset)
        {
            uint v;
            if(randoms.Contains(offset))
            {
                v = NextRandom(offset);
            }
            else
            {
                v = storage[offset / 4];
            }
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

        protected uint Peek(long offset)
        {
            return storage[offset / 4];
        }

        private uint NextRandom(long offset)
        {
            if(randomStuck.TryGetValue(offset, out var st))
            {
                if(st.AfterReads > 0)
                {
                    st.AfterReads--;
                }
                else if(st.StuckRemaining > 0)
                {
                    if(!st.Logged)
                    {
                        st.Logged = true;
                        this.Log(LogLevel.Info, "rng: stuck fault injected");
                    }
                    st.StuckRemaining--;
                    if(st.StuckRemaining == 0)
                    {
                        randomStuck.Remove(offset);
                    }
                    return st.StuckValue;
                }
            }
            return (uint)random.Next() ^ ((uint)random.Next() << 16);
        }

        private class RandomStuckState
        {
            public uint AfterReads;
            public uint StuckRemaining;
            public uint StuckValue;
            public bool Logged;
        }

        private readonly long size;
        private readonly bool logAccesses;
        private readonly uint[] storage;
        private readonly Dictionary<long, uint> forceSet = new Dictionary<long, uint>();
        private readonly Dictionary<long, uint> clearOnWrite = new Dictionary<long, uint>();
        private readonly Dictionary<long, List<(int, int)>> mirrors = new Dictionary<long, List<(int, int)>>();
        private readonly HashSet<long> randoms = new HashSet<long>();
        private readonly Dictionary<long, RandomStuckState> randomStuck = new Dictionary<long, RandomStuckState>();
        private readonly System.Random random = new System.Random(0x5EED);
        private readonly Dictionary<long, uint> presets = new Dictionary<long, uint>();
    }
}
