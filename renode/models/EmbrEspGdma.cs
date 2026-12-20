//
// Embr ESP32-P4 twin: AXI general DMA (AXI_DMA, 0x5008A000): three RX ("in")
// and three TX ("out") channels walking ESP-IDF dma_descriptor_t lists
// (dw0: size[11:0], length[23:12], err_eof[28], suc_eof[30], owner[31];
// buffer; next) in system memory.
//
// A channel serves the peripheral named by its PERI_SEL (SPI2 = 1, ...).
// OUTLINK_START/RESTART (LINK1 bit 1/2, list at LINK2) arm a TX channel;
// the peripheral pulls bytes (PullOut): each finished descriptor gives
// OUT_DONE (owner written back to 0 when OUT_AUTO_WRBACK), the one with
// suc_eof OUT_EOF + OUT_TOTAL_EOF and OUT_EOF_DES_ADDR. INLINK_START (bit 2)
// arms an RX channel; the peripheral pushes bytes (PushIn) that fill
// descriptors up to `size`, set `length`, owner 0, and on end of frame
// suc_eof, IN_SUC_EOF, IN_SUC_EOF_DES_ADDR; IN_DONE per descriptor.
// With OUT/IN_CHECK_OWNER a descriptor the CPU still owns stops the channel
// (OUT/IN_DSCR_ERR). OUT/IN_RST reset a channel. *_RESET_AVAIL read 1.
// Interrupts: per-channel INT_RAW/ST/ENA/CLR; outputs In0..In2, Out0..Out2
// (ETS_AXI_PDMA_IN_CH0..2 = 62..64, OUT_CH0..2 = 65..67).
//
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrEspGdma : EmbrEspRegs
    {
        public EmbrEspGdma(IMachine machine) : base(machine, 0x1000)
        {
            this.machine = machine;
            In0 = new GPIO(); In1 = new GPIO(); In2 = new GPIO();
            Out0 = new GPIO(); Out1 = new GPIO(); Out2 = new GPIO();
            inIrq = new[] { In0, In1, In2 };
            outIrq = new[] { Out0, Out1, Out2 };
            for(var c = 0; c < Channels; c++)
            {
                Preset(InResetAvail + 4 * c, 1);
                Preset(OutResetAvail + 4 * c, 1);
            }
        }

        public GPIO In0 { get; }
        public GPIO In1 { get; }
        public GPIO In2 { get; }
        public GPIO Out0 { get; }
        public GPIO Out1 { get; }
        public GPIO Out2 { get; }

        public override void Reset()
        {
            base.Reset();
            for(var c = 0; c < Channels; c++)
            {
                outCur[c] = inCur[c] = 0;
                outOff[c] = inOff[c] = 0;
                outRun[c] = inRun[c] = false;
                inIrq[c].Set(false);
                outIrq[c].Set(false);
            }
        }

        // Reads up to count bytes for peripheral `peri`; returns how many it got.
        public int PullOut(int peri, byte[] dst, int count)
        {
            var c = FindChannel(OutBase, peri, outRun);
            if(c < 0)
            {
                this.Log(LogLevel.Warning, "TX request from peripheral {0}: no running out channel", peri);
                return 0;
            }
            var b = OutBase + c * Stride;
            var got = 0;
            while(got < count && outRun[c] && outCur[c] != 0)
            {
                var d = outCur[c];
                var dw0 = machine.SystemBus.ReadDoubleWord(d);
                if((dw0 & Owner) == 0 && (Peek(b + Conf1) & CheckOwner) != 0)
                {
                    Raise(b, OutDscrErr, outIrq[c]);
                    outRun[c] = false;
                    break;
                }
                var len = (int)((dw0 >> 12) & 0xFFF);
                var buf = machine.SystemBus.ReadDoubleWord(d + 4);
                var take = Math.Min(len - outOff[c], count - got);
                if(take > 0)
                {
                    var bytes = machine.SystemBus.ReadBytes(buf + (ulong)outOff[c], take);
                    Array.Copy(bytes, 0, dst, got, take);
                    got += take;
                    outOff[c] += take;
                }
                if(outOff[c] >= len)
                {
                    FinishOut(c, d, dw0);
                }
            }
            return got;
        }

        // Writes data for peripheral `peri`; eof closes the frame.
        public int PushIn(int peri, byte[] src, bool eof)
        {
            var c = FindChannel(InBase, peri, inRun);
            if(c < 0)
            {
                this.Log(LogLevel.Warning, "RX data from peripheral {0}: no running in channel", peri);
                return 0;
            }
            var b = InBase + c * Stride;
            var put = 0;
            while(inRun[c] && inCur[c] != 0 && (put < src.Length || (eof && put == src.Length)))
            {
                var d = inCur[c];
                var dw0 = machine.SystemBus.ReadDoubleWord(d);
                if((dw0 & Owner) == 0 && (Peek(b + Conf1) & CheckOwner) != 0)
                {
                    Raise(b, InDscrErr, inIrq[c]);
                    inRun[c] = false;
                    break;
                }
                var size = (int)(dw0 & 0xFFF);
                var buf = machine.SystemBus.ReadDoubleWord(d + 4);
                var take = Math.Min(size - inOff[c], src.Length - put);
                if(take > 0)
                {
                    var chunk = new byte[take];
                    Array.Copy(src, put, chunk, 0, take);
                    machine.SystemBus.WriteBytes(chunk, buf + (ulong)inOff[c]);
                    put += take;
                    inOff[c] += take;
                }
                var full = inOff[c] >= size;
                var last = eof && put == src.Length;
                if(!full && !last)
                {
                    break;
                }
                var w = (dw0 & ~(0xFFFU << 12) & ~Owner & ~SucEof) | ((uint)inOff[c] << 12);
                if(last)
                {
                    w |= SucEof;
                }
                machine.SystemBus.WriteDoubleWord(d, w);
                Raise(b, InDone, inIrq[c]);
                var next = machine.SystemBus.ReadDoubleWord(d + 8);
                inOff[c] = 0;
                inCur[c] = next;
                if(last)
                {
                    Poke(b + InSucEofDes, (uint)d);
                    Raise(b, InSucEof, inIrq[c]);
                    break;
                }
                if(next == 0)
                {
                    Raise(b, InDscrEmpty, inIrq[c]);
                    inRun[c] = false;
                }
            }
            return put;
        }

        public override void WriteDoubleWord(long offset, uint value)
        {
            if(offset < InBase + Channels * Stride)
            {
                var c = (int)(offset / Stride);
                var r = offset % Stride;
                var b = InBase + c * Stride;
                if(HandleInt(b, r, value, inIrq[c]))
                {
                    return;
                }
                base.WriteDoubleWord(offset, value);
                if(r == Conf0 && (value & 1) != 0)
                {
                    inRun[c] = false; inCur[c] = 0; inOff[c] = 0;
                }
                else if(r == Link1)
                {
                    if((value & (1U << 1)) != 0) { inRun[c] = false; }                     // STOP
                    if((value & (1U << 2)) != 0) { inCur[c] = Peek(b + Link2); inOff[c] = 0; inRun[c] = true; }  // START
                    if((value & (1U << 3)) != 0) { inRun[c] = inCur[c] != 0; }            // RESTART
                    Poke(offset, value & 1U);
                }
                return;
            }
            if(offset >= OutBase && offset < OutBase + Channels * Stride)
            {
                var c = (int)((offset - OutBase) / Stride);
                var r = (offset - OutBase) % Stride;
                var b = OutBase + c * Stride;
                if(HandleInt(b, r, value, outIrq[c]))
                {
                    return;
                }
                base.WriteDoubleWord(offset, value);
                if(r == Conf0 && (value & 1) != 0)
                {
                    outRun[c] = false; outCur[c] = 0; outOff[c] = 0;
                }
                else if(r == Link1)
                {
                    if((value & (1U << 0)) != 0) { outRun[c] = false; }                    // STOP
                    if((value & (1U << 1)) != 0) { outCur[c] = Peek(b + Link2); outOff[c] = 0; outRun[c] = true; }  // START
                    if((value & (1U << 2)) != 0) { outRun[c] = outCur[c] != 0; }           // RESTART
                    Poke(offset, 0);
                }
                return;
            }
            if(offset >= InResetAvail && offset <= OutResetAvail + 8)
            {
                return;
            }
            base.WriteDoubleWord(offset, value);
        }

        private void FinishOut(int c, ulong d, uint dw0)
        {
            var b = OutBase + c * Stride;
            if((Peek(b + Conf0) & AutoWrback) != 0)
            {
                machine.SystemBus.WriteDoubleWord(d, dw0 & ~Owner);
            }
            Raise(b, OutDone, outIrq[c]);
            var next = machine.SystemBus.ReadDoubleWord(d + 8);
            outOff[c] = 0;
            if((dw0 & SucEof) != 0)
            {
                Poke(b + OutEofDes, (uint)d);
                Raise(b, OutEof | OutTotalEof, outIrq[c]);
                outCur[c] = next;
                outRun[c] = false;
                return;
            }
            outCur[c] = next;
            if(next == 0)
            {
                outRun[c] = false;
            }
        }

        private int FindChannel(long baseOff, int peri, bool[] running)
        {
            var fallback = -1;
            for(var c = 0; c < Channels; c++)
            {
                if((Peek(baseOff + c * Stride + PeriSel) & 0x3F) == (uint)peri)
                {
                    if(running[c])
                    {
                        return c;
                    }
                    fallback = c;
                }
            }
            return fallback;
        }

        private bool HandleInt(long b, long r, uint value, GPIO irq)
        {
            switch(r)
            {
            case IntRaw: case IntSt:
                return true;
            case IntClr:
                Poke(b + IntRaw, Peek(b + IntRaw) & ~value);
                UpdateIrq(b, irq);
                return true;
            case IntEna:
                Poke(b + IntEna, value);
                UpdateIrq(b, irq);
                return true;
            }
            return false;
        }

        private void Raise(long b, uint bits, GPIO irq)
        {
            Poke(b + IntRaw, Peek(b + IntRaw) | bits);
            UpdateIrq(b, irq);
        }

        private void UpdateIrq(long b, GPIO irq)
        {
            var st = Peek(b + IntRaw) & Peek(b + IntEna);
            Poke(b + IntSt, st);
            irq.Set(st != 0);
        }

        private const int Channels = 3;
        private const long Stride = 0x68, InBase = 0x0, OutBase = 0x138;
        private const long IntRaw = 0x0, IntSt = 0x4, IntEna = 0x8, IntClr = 0xC;
        private const long Conf0 = 0x10, Conf1 = 0x14, Link1 = 0x20, Link2 = 0x24;
        private const long InSucEofDes = 0x2C, OutEofDes = 0x2C, PeriSel = 0x44;
        private const long InResetAvail = 0x28C, OutResetAvail = 0x298;
        private const uint Owner = 1U << 31, SucEof = 1U << 30, CheckOwner = 1U << 12, AutoWrback = 1U << 2;
        private const uint InDone = 1U << 0, InSucEof = 1U << 1, InDscrErr = 1U << 3, InDscrEmpty = 1U << 4;
        private const uint OutDone = 1U << 0, OutEof = 1U << 1, OutDscrErr = 1U << 2, OutTotalEof = 1U << 3;

        private readonly IMachine machine;
        private readonly GPIO[] inIrq;
        private readonly GPIO[] outIrq;
        private readonly ulong[] outCur = new ulong[Channels];
        private readonly ulong[] inCur = new ulong[Channels];
        private readonly int[] outOff = new int[Channels];
        private readonly int[] inOff = new int[Channels];
        private readonly bool[] outRun = new bool[Channels];
        private readonly bool[] inRun = new bool[Channels];
    }
}
