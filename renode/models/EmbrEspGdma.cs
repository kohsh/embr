//
// Embr ESP twins: general DMA (P4 AXI_DMA 0x5008A000): three RX ("in")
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
// ESP32-S3 layout (`s3: true`, GDMA at 0x6003F000): five channel pairs at a
// 0xC0 stride, RX at +0x00 and TX at +0x60; per side CONF0/CONF1, INT
// RAW/ST/ENA/CLR at +0x08..+0x14, LINK (+0x20: the descriptor address bits
// 19:0 in internal SRAM 0x3FCxxxxx, with STOP/START/RESTART at bits 21..23 RX
// and 20..22 TX), the EOF descriptor address at +0x28, PERI_SEL at +0x48
// (resets to 0x3F, none; SPI2 = 0). Outputs In0..In4, Out0..Out4.
//
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrEspGdma : EmbrEspRegs
    {
        public EmbrEspGdma(IMachine machine, bool s3 = false) : base(machine, 0x1000)
        {
            this.machine = machine;
            this.s3 = s3;
            Channels = s3 ? 5 : 3;
            Stride = s3 ? 0xC0 : 0x68;
            OutBase = s3 ? 0x60 : 0x138;
            IntRaw = s3 ? 0x8 : 0x0; IntSt = s3 ? 0xC : 0x4; IntEna = s3 ? 0x10 : 0x8; IntClr = s3 ? 0x14 : 0xC;
            Conf0 = s3 ? 0x0 : 0x10; Conf1 = s3 ? 0x4 : 0x14;
            Link1 = 0x20; Link2 = s3 ? 0x20 : 0x24;
            InSucEofDes = s3 ? 0x28 : 0x2C; OutEofDes = s3 ? 0x28 : 0x2C;
            PeriSel = s3 ? 0x48 : 0x44;
            In0 = new GPIO(); In1 = new GPIO(); In2 = new GPIO(); In3 = new GPIO(); In4 = new GPIO();
            Out0 = new GPIO(); Out1 = new GPIO(); Out2 = new GPIO(); Out3 = new GPIO(); Out4 = new GPIO();
            inIrq = new[] { In0, In1, In2, In3, In4 };
            outIrq = new[] { Out0, Out1, Out2, Out3, Out4 };
            for(var c = 0; c < Channels; c++)
            {
                if(s3)
                {
                    Preset(InBase + c * Stride + PeriSel, 0x3F);
                    Preset(OutBase + c * Stride + PeriSel, 0x3F);
                }
                else
                {
                    Preset(InResetAvail + 4 * c, 1);
                    Preset(OutResetAvail + 4 * c, 1);
                }
            }
        }

        public GPIO In0 { get; }
        public GPIO In1 { get; }
        public GPIO In2 { get; }
        public GPIO Out0 { get; }
        public GPIO Out1 { get; }
        public GPIO Out2 { get; }
        public GPIO In3 { get; }
        public GPIO In4 { get; }
        public GPIO Out3 { get; }
        public GPIO Out4 { get; }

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
            if(s3 && offset < Channels * Stride && offset % Stride >= OutBase)
            {
                WriteOut((int)(offset / Stride), offset % Stride - OutBase, offset, value);
                return;
            }
            if(offset < (s3 ? Channels * Stride : InBase + Channels * Stride))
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
                    var sh = s3 ? 20 : 0;   // STOP / START / RESTART at bits 1..3 (P4), 21..23 (S3)
                    if((value & (1U << (1 + sh))) != 0) { inRun[c] = false; }
                    if((value & (1U << (2 + sh))) != 0) { inCur[c] = LinkAddress(b); inOff[c] = 0; inRun[c] = true; }
                    if((value & (1U << (3 + sh))) != 0) { inRun[c] = inCur[c] != 0; }
                    Poke(offset, s3 ? value & ~(7U << 21) : value & 1U);
                }
                return;
            }
            if(!s3 && offset >= OutBase && offset < OutBase + Channels * Stride)
            {
                WriteOut((int)((offset - OutBase) / Stride), (offset - OutBase) % Stride, offset, value);
                return;
            }
            if(!s3 && offset >= InResetAvail && offset <= OutResetAvail + 8)
            {
                return;
            }
            base.WriteDoubleWord(offset, value);
        }

        private void WriteOut(int c, long r, long offset, uint value)
        {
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
                var sh = s3 ? 20 : 0;   // STOP / START / RESTART at bits 0..2 (P4), 20..22 (S3)
                if((value & (1U << sh)) != 0) { outRun[c] = false; }
                if((value & (1U << (1 + sh))) != 0) { outCur[c] = LinkAddress(b); outOff[c] = 0; outRun[c] = true; }
                if((value & (1U << (2 + sh))) != 0) { outRun[c] = outCur[c] != 0; }
                Poke(offset, s3 ? value & ~(7U << 20) : 0);
            }
        }

        // The descriptor list a START arms: LINK2 (P4), LINK's 20-bit offset
        // into internal SRAM (S3).
        private ulong LinkAddress(long b) => s3 ? 0x3FC00000UL | (Peek(b + Link1) & 0xFFFFF) : Peek(b + Link2);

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
            if(r == IntRaw || r == IntSt)
            {
                return true;
            }
            if(r == IntClr)
            {
                Poke(b + IntRaw, Peek(b + IntRaw) & ~value);
                UpdateIrq(b, irq);
                return true;
            }
            if(r == IntEna)
            {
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

        private const int MaxChannels = 5;
        private const long InBase = 0x0;
        private readonly int Channels;
        private readonly long Stride, OutBase;
        private readonly long IntRaw, IntSt, IntEna, IntClr;
        private readonly long Conf0, Conf1, Link1, Link2;
        private readonly long InSucEofDes, OutEofDes, PeriSel;
        private readonly bool s3;
        private const long InResetAvail = 0x28C, OutResetAvail = 0x298;
        private const uint Owner = 1U << 31, SucEof = 1U << 30, CheckOwner = 1U << 12, AutoWrback = 1U << 2;
        private const uint InDone = 1U << 0, InSucEof = 1U << 1, InDscrErr = 1U << 3, InDscrEmpty = 1U << 4;
        private const uint OutDone = 1U << 0, OutEof = 1U << 1, OutDscrErr = 1U << 2, OutTotalEof = 1U << 3;

        private readonly IMachine machine;
        private readonly GPIO[] inIrq;
        private readonly GPIO[] outIrq;
        private readonly ulong[] outCur = new ulong[MaxChannels];
        private readonly ulong[] inCur = new ulong[MaxChannels];
        private readonly int[] outOff = new int[MaxChannels];
        private readonly int[] inOff = new int[MaxChannels];
        private readonly bool[] outRun = new bool[MaxChannels];
        private readonly bool[] inRun = new bool[MaxChannels];
    }
}
