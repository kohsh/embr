//
// EmbrSt7789.cs - An ST7789 LCD controller on SPI: CASET, RASET, RAMWR (big
// endian RGB565), DISPON and DISPOFF into a framebuffer that
// EmbrPanelBridge.cs streams to embr::sim_panel and the monitor can save as
// a PPM.
//
// GPIO inputs: 0 = CS (active low), 1 = DC (0 command, 1 data), 2 = RST
// (active low). The panel's size comes from the platform description
// (`width:` / `height:`).
//
using System;
using System.Collections.Generic;
using System.IO;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.SPI;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrSt7789 : ISPIPeripheral, IGPIOReceiver
    {
        public const int PinCs = 0;
        public const int PinDc = 1;
        public const int PinRst = 2;

        public int LcdWidth { get; }
        public int LcdHeight { get; }

        private readonly object fbLock = new object();
        private readonly ushort[] framebuffer;
        private volatile bool dirty;

        private bool dcData = true;
        private bool displayOn;
        private byte currentCmd;
        private readonly byte[] cmdParamBuf = new byte[8];
        private int cmdParamIdx;
        private int colStart;
        private int colEnd;
        private int rowStart;
        private int rowEnd;
        private int curX;
        private int curY;
        private bool hasHighByte;
        private byte highByte;

        private long spiBytesRx;
        private long pixelsWritten;
        private long ramwrCount;

        public EmbrSt7789(int width = 320, int height = 240)
        {
            if (width <= 0 || height <= 0 || width > 4096 || height > 4096)
            {
                throw new ArgumentException($"Invalid panel size {width}x{height}");
            }
            LcdWidth = width;
            LcdHeight = height;
            framebuffer = new ushort[width * height];
            colEnd = width - 1;
            rowEnd = height - 1;
        }

        /// True when the picture changed since the last CopyFrame().
        public bool Dirty => dirty;

        public bool DisplayOn => displayOn;

        public void Reset()
        {
            lock (fbLock)
            {
                Array.Clear(framebuffer, 0, framebuffer.Length);
                dirty = true;
            }
            dcData = true;
            displayOn = false;
            currentCmd = 0;
            cmdParamIdx = 0;
            hasHighByte = false;
            colStart = 0;
            colEnd = LcdWidth - 1;
            rowStart = 0;
            rowEnd = LcdHeight - 1;
            curX = 0;
            curY = 0;
        }

        public void OnGPIO(int number, bool value)
        {
            switch (number)
            {
                case PinDc:
                    dcData = value;
                    break;
                case PinRst:
                    if (!value)
                    {
                        displayOn = false;
                        hasHighByte = false;
                    }
                    break;
            }
        }

        public byte Transmit(byte data)
        {
            spiBytesRx++;
            if (!dcData)
            {
                Command(data);
                return 0xFF;
            }
            switch (currentCmd)
            {
                case 0x2A: // CASET
                    if (Param(data))
                    {
                        colStart = (cmdParamBuf[0] << 8) | cmdParamBuf[1];
                        colEnd = Math.Min((cmdParamBuf[2] << 8) | cmdParamBuf[3], LcdWidth - 1);
                    }
                    break;
                case 0x2B: // RASET
                    if (Param(data))
                    {
                        rowStart = (cmdParamBuf[0] << 8) | cmdParamBuf[1];
                        rowEnd = Math.Min((cmdParamBuf[2] << 8) | cmdParamBuf[3], LcdHeight - 1);
                    }
                    break;
                case 0x2C: // RAMWR
                    Pixel(data);
                    break;
            }
            return 0xFF;
        }

        public void FinishTransmission()
        {
            hasHighByte = false;
        }

        /// Copies the framebuffer (RGB565, little endian) into @p dst at
        /// @p offset and clears Dirty.
        public void CopyFrame(byte[] dst, int offset)
        {
            lock (fbLock)
            {
                Buffer.BlockCopy(framebuffer, 0, dst, offset, framebuffer.Length * 2);
                dirty = false;
            }
        }

        // ==== Monitor helpers ====

        public long GetSpiBytesRx() => spiBytesRx;
        public long GetPixelsWritten() => pixelsWritten;
        public long GetRamwrCount() => ramwrCount;
        public bool IsDisplayOn() => displayOn;

        public int GetNonBlackPixels()
        {
            int count = 0;
            lock (fbLock)
            {
                foreach (var px in framebuffer)
                {
                    if (px != 0)
                    {
                        count++;
                    }
                }
            }
            return count;
        }

        public int GetUniqueColors()
        {
            lock (fbLock)
            {
                return new HashSet<ushort>(framebuffer).Count;
            }
        }

        public void SaveFramebufferPpm(string path)
        {
            byte[] rgb = new byte[LcdWidth * LcdHeight * 3];
            lock (fbLock)
            {
                for (int i = 0; i < framebuffer.Length; ++i)
                {
                    ushort px = framebuffer[i];
                    rgb[i * 3 + 0] = (byte)(((px >> 11) & 0x1F) * 255 / 31);
                    rgb[i * 3 + 1] = (byte)(((px >> 5) & 0x3F) * 255 / 63);
                    rgb[i * 3 + 2] = (byte)((px & 0x1F) * 255 / 31);
                }
            }
            using (var fs = File.Create(path))
            {
                var header = System.Text.Encoding.ASCII.GetBytes($"P6\n{LcdWidth} {LcdHeight}\n255\n");
                fs.Write(header, 0, header.Length);
                fs.Write(rgb, 0, rgb.Length);
            }
        }

        private void Command(byte cmd)
        {
            currentCmd = cmd;
            cmdParamIdx = 0;
            hasHighByte = false;
            switch (cmd)
            {
                case 0x29: // DISPON
                    displayOn = true;
                    dirty = true;
                    break;
                case 0x28: // DISPOFF
                    displayOn = false;
                    dirty = true;
                    break;
                case 0x2C: // RAMWR
                    curX = colStart;
                    curY = rowStart;
                    ramwrCount++;
                    break;
            }
        }

        // Stores a 4-byte window parameter; true once all four are in.
        private bool Param(byte data)
        {
            if (cmdParamIdx >= 4)
            {
                return false;
            }
            cmdParamBuf[cmdParamIdx++] = data;
            return cmdParamIdx == 4;
        }

        private void Pixel(byte data)
        {
            if (!hasHighByte)
            {
                highByte = data;
                hasHighByte = true;
                return;
            }
            hasHighByte = false;
            if (curX >= 0 && curX < LcdWidth && curY >= 0 && curY < LcdHeight)
            {
                lock (fbLock)
                {
                    framebuffer[curY * LcdWidth + curX] = (ushort)((highByte << 8) | data);
                    dirty = true;
                }
                pixelsWritten++;
            }
            if (++curX > colEnd)
            {
                curX = colStart;
                if (++curY > rowEnd)
                {
                    curY = rowStart;
                }
            }
        }
    }
}
