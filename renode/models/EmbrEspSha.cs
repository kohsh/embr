//
// Embr ESP32-P4 twin: Espressif SHA accelerator (typical-mode SHA-1 / SHA-224 / SHA-256).
//
// START loads the mode's initial state and hashes the M_MEM block; CONTINUE
// hashes M_MEM onto H_MEM. M_MEM and H_MEM hold big-endian words, so the
// digest bytes read straight out of H_MEM. The block finishes at once
// (BUSY reads 0).
//
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrEspSha : IDoubleWordPeripheral, IKnownSize
    {
        public EmbrEspSha(IMachine machine)
        {
            Reset();
        }

        public long Size => 0x100;

        public uint ReadDoubleWord(long offset)
        {
            if(offset >= HMem && offset < HMem + 0x40)
            {
                return Swap(h[(offset - HMem) / 4]);
            }
            if(offset >= MMem && offset < MMem + 0x40)
            {
                return Swap(m[(offset - MMem) / 4]);
            }
            switch(offset)
            {
            case Mode: return mode;
            case Busy: return 0;
            case Date: return 0x20190402;
            default: return 0;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            if(offset >= HMem && offset < HMem + 0x40)
            {
                h[(offset - HMem) / 4] = Swap(value);
                return;
            }
            if(offset >= MMem && offset < MMem + 0x40)
            {
                m[(offset - MMem) / 4] = Swap(value);
                return;
            }
            switch(offset)
            {
            case Mode:
                mode = value & 0x7;
                break;
            case Start:
                LoadInitialState();
                Compress();
                break;
            case Continue:
                Compress();
                break;
            case DmaStart:
            case DmaContinue:
                this.Log(LogLevel.Error, "sha: DMA mode is not modelled");
                break;
            }
        }

        public void Reset()
        {
            Array.Clear(h, 0, h.Length);
            Array.Clear(m, 0, m.Length);
            mode = 2;
        }

        private void LoadInitialState()
        {
            Array.Clear(h, 0, h.Length);
            switch(mode)
            {
            case 0: Array.Copy(Sha1Iv, h, Sha1Iv.Length); break;
            case 1: Array.Copy(Sha224Iv, h, Sha224Iv.Length); break;
            case 2: Array.Copy(Sha256Iv, h, Sha256Iv.Length); break;
            default: this.Log(LogLevel.Error, "sha: mode {0} is not modelled", mode); break;
            }
        }

        private void Compress()
        {
            if(mode == 0)
            {
                CompressSha1();
            }
            else if(mode == 1 || mode == 2)
            {
                CompressSha256();
            }
        }

        private void CompressSha256()
        {
            var w = new uint[64];
            Array.Copy(m, w, 16);
            for(var i = 16; i < 64; i++)
            {
                var s0 = Ror(w[i - 15], 7) ^ Ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
                var s1 = Ror(w[i - 2], 17) ^ Ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
                w[i] = w[i - 16] + s0 + w[i - 7] + s1;
            }
            uint a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
            for(var i = 0; i < 64; i++)
            {
                var S1 = Ror(e, 6) ^ Ror(e, 11) ^ Ror(e, 25);
                var ch = (e & f) ^ (~e & g);
                var t1 = hh + S1 + ch + K256[i] + w[i];
                var S0 = Ror(a, 2) ^ Ror(a, 13) ^ Ror(a, 22);
                var maj = (a & b) ^ (a & c) ^ (b & c);
                var t2 = S0 + maj;
                hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
            }
            h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
        }

        private void CompressSha1()
        {
            var w = new uint[80];
            Array.Copy(m, w, 16);
            for(var i = 16; i < 80; i++)
            {
                w[i] = Rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
            }
            uint a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
            for(var i = 0; i < 80; i++)
            {
                uint f, k;
                if(i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
                else if(i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
                else if(i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
                else { f = b ^ c ^ d; k = 0xCA62C1D6; }
                var t = Rol(a, 5) + f + e + k + w[i];
                e = d; d = c; c = Rol(b, 30); b = a; a = t;
            }
            h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
        }

        private static uint Ror(uint x, int n) => (x >> n) | (x << (32 - n));
        private static uint Rol(uint x, int n) => (x << n) | (x >> (32 - n));
        private static uint Swap(uint x) => (x >> 24) | ((x >> 8) & 0xFF00) | ((x << 8) & 0xFF0000) | (x << 24);

        private const long Mode = 0x00;
        private const long Start = 0x10;
        private const long Continue = 0x14;
        private const long Busy = 0x18;
        private const long DmaStart = 0x1C;
        private const long DmaContinue = 0x20;
        private const long Date = 0x2C;
        private const long HMem = 0x40;
        private const long MMem = 0x80;

        private static readonly uint[] Sha1Iv = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };
        private static readonly uint[] Sha224Iv = { 0xC1059ED8, 0x367CD507, 0x3070DD17, 0xF70E5939, 0xFFC00B31, 0x68581511, 0x64F98FA7, 0xBEFA4FA4 };
        private static readonly uint[] Sha256Iv = { 0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A, 0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19 };
        private static readonly uint[] K256 = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
            0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
            0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
            0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
            0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
            0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
            0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
            0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2 };

        private readonly uint[] h = new uint[16];
        private readonly uint[] m = new uint[16];
        private uint mode;
    }
}
