// RP2350 PIO0/PIO1 quadrature encoder peripheral model for Renode.
//
// Models PIO registers (`CTRL` 0x000, `FSTAT` 0x004, `TXF0..3` 0x010..0x01C,
// `RXF0..3` 0x020..0x02C, `INSTR_MEM0..31` 0x048..0x0C4, `SM0..3` 0x0C8..0x127)
// plus count mirror registers at 0x0F00..0x0F0C (`0x50200F00` SM0, `0x50200F04`
// SM1, matching EmbrQuadEncoder.cs `counterAddress:`).
//
// Writing a count to 0x0F00 + sm*4 updates the mirror and pushes the count into
// SM[sm]'s RX FIFO (clearing `FSTAT.RXEMPTY` bit `8 + sm`) so `quad_timer.c`
// (`s_drainRxFifo`) reads it via `pio_sm_get()`.

using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrRp2350PioEncoder :
        IDoubleWordPeripheral,
        IKnownSize
    {
        private const int SmCount = 4;
        private const int MaxRxFifo = 8;

        private readonly object sync = new object();
        private readonly Queue<uint>[] rxFifos = new Queue<uint>[SmCount];
        private readonly uint[] lastSample = new uint[SmCount];
        private readonly uint[] mirrorCounts = new uint[SmCount];
        private readonly uint[] instrMem = new uint[32];
        private readonly uint[,] smRegs = new uint[SmCount, 6];
        private uint ctrl;
        private uint fdebug;
        private uint inputSyncBypass;

        public EmbrRp2350PioEncoder()
        {
            for (int i = 0; i < SmCount; i++)
            {
                rxFifos[i] = new Queue<uint>();
            }
            Reset();
        }

        public long Size => 0x4000;

        public void Reset()
        {
            lock (sync)
            {
                ctrl = 0;
                fdebug = 0;
                inputSyncBypass = 0;
                Array.Clear(lastSample, 0, SmCount);
                Array.Clear(mirrorCounts, 0, SmCount);
                Array.Clear(instrMem, 0, instrMem.Length);
                Array.Clear(smRegs, 0, smRegs.Length);
                for (int i = 0; i < SmCount; i++)
                {
                    rxFifos[i].Clear();
                }
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            long regOff = offset & 0xFFFL;
            lock (sync)
            {
                if (regOff == 0x000)
                {
                    return ctrl;
                }
                if (regOff == 0x004) // FSTAT
                {
                    uint rxEmpty = 0;
                    uint rxFull = 0;
                    for (int sm = 0; sm < SmCount; sm++)
                    {
                        if (rxFifos[sm].Count == 0) rxEmpty |= 1U << (8 + sm);
                        if (rxFifos[sm].Count >= MaxRxFifo) rxFull |= 1U << sm;
                    }
                    uint txEmpty = 0x0F000000U;
                    return txEmpty | rxEmpty | rxFull;
                }
                if (regOff == 0x008)
                {
                    return fdebug;
                }
                if (regOff >= 0x020 && regOff <= 0x02C) // RXF0..RXF3
                {
                    int sm = (int)((regOff - 0x020) >> 2);
                    if (rxFifos[sm].Count > 0)
                    {
                        lastSample[sm] = rxFifos[sm].Dequeue();
                    }
                    return lastSample[sm];
                }
                if (regOff == 0x038)
                {
                    return inputSyncBypass;
                }
                if (regOff >= 0x048 && regOff < 0x0C8)
                {
                    return instrMem[(regOff - 0x048) >> 2];
                }
                if (regOff >= 0x0C8 && regOff < 0x128)
                {
                    int rel = (int)(regOff - 0x0C8);
                    return smRegs[rel / 24, (rel % 24) >> 2];
                }
                if (regOff >= 0xF00 && regOff <= 0xF0C)
                {
                    int sm = (int)((regOff - 0xF00) >> 2);
                    return mirrorCounts[sm];
                }
                return 0U;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            long alias = (offset >> 12) & 0x3L;
            long regOff = offset & 0xFFFL;
            lock (sync)
            {
                if (regOff == 0x000)
                {
                    ctrl = ApplyAlias(ctrl, alias, value);
                    return;
                }
                if (regOff == 0x008)
                {
                    fdebug &= ~value;
                    return;
                }
                if (regOff == 0x038)
                {
                    inputSyncBypass = ApplyAlias(inputSyncBypass, alias, value);
                    return;
                }
                if (regOff >= 0x048 && regOff < 0x0C8)
                {
                    int idx = (int)((regOff - 0x048) >> 2);
                    instrMem[idx] = ApplyAlias(instrMem[idx], alias, value);
                    return;
                }
                if (regOff >= 0x0C8 && regOff < 0x128)
                {
                    int rel = (int)(regOff - 0x0C8);
                    int sm = rel / 24;
                    int field = (rel % 24) >> 2;
                    smRegs[sm, field] = ApplyAlias(smRegs[sm, field], alias, value);
                    return;
                }
                if (regOff >= 0xF00 && regOff <= 0xF0C)
                {
                    int sm = (int)((regOff - 0xF00) >> 2);
                    uint next = ApplyAlias(mirrorCounts[sm], alias, value);
                    mirrorCounts[sm] = next;
                    if (rxFifos[sm].Count >= MaxRxFifo)
                    {
                        rxFifos[sm].Dequeue();
                    }
                    rxFifos[sm].Enqueue(next);
                }
            }
        }

        private static uint ApplyAlias(uint current, long alias, uint value)
        {
            switch (alias)
            {
                case 1: return current ^ value;
                case 2: return current | value;
                case 3: return current & ~value;
                default: return value;
            }
        }
    }
}
