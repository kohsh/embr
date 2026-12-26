//
// EmbrSpiNor.cs - 25-series SPI NOR flash digital twin for Renode (Winbond
// W25Q32JV / W25Q128JV datasheet behavior):
//   - s8.2.34 Read JEDEC ID (0x9F)
//   - s8.2.4  Write Enable (0x06) & s8.2.5 Write Disable (0x04)
//   - s8.2.6  Read Status Register-1 (0x05): WIP (bit 0), WEL (bit 1), BP (bits 4:2)
//   - s8.2.7  Write Status Register-1 (0x01)
//   - s8.2.8  Read Data (0x03) & s8.2.10 Fast Read (0x0B)
//   - s8.2.21 Page Program (0x02): AND-only bit clearing, 256-byte page wrap
//   - s8.2.23 Sector Erase 4 KB (0x20), s8.2.25 Block Erase 64 KB (0xD8),
//             s8.2.26 Chip Erase (0xC7/0x60)
//   - s7.1.1  Busy protection: while WIP=1, all instructions except RDSR1 are
//             ignored and logged as errors.
//   - Chip select (IGPIOReceiver input 0, active low) frames every command and
//     commits write/erase operations on its rising edge.
//
using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.SPI;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrSpiNor : ISPIPeripheral, IGPIOReceiver
    {
        public const int PinCs = 0;

        private const byte CmdWriteSr1    = 0x01;
        private const byte CmdPageProgram = 0x02;
        private const byte CmdRead        = 0x03;
        private const byte CmdWrdi        = 0x04;
        private const byte CmdRdsr1       = 0x05;
        private const byte CmdWren        = 0x06;
        private const byte CmdFastRead    = 0x0B;
        private const byte CmdSectorErase = 0x20;
        private const byte CmdChipErase1  = 0x60;
        private const byte CmdRdid        = 0x9F;
        private const byte CmdChipErase2  = 0xC7;
        private const byte CmdBlockErase  = 0xD8;

        private const uint PageSize   = 256;
        private const uint SectorSize = 4096;
        private const uint BlockSize  = 65536;

        private readonly IMachine machine;
        private readonly byte[] memory;
        private readonly uint sizeBytes;
        private readonly byte jedecMfr;
        private readonly byte jedecType;
        private readonly byte jedecCap;
        private readonly ulong pageProgramUs;
        private readonly ulong sectorEraseUs;
        private readonly ulong blockEraseUs;
        private readonly ulong chipEraseUs;

        private bool csGpioWired;
        private bool csHigh = true;
        private bool wel;
        private byte sr1NonVolatile; // BP0..BP2, TB, SEC
        private bool forcedProtect;
        private ulong busyUntilUs;

        // Current SPI command transaction state (reset on CS falling edge).
        private bool inCmd;
        private byte opcode;
        private int byteIndex;
        private uint address;
        private readonly byte[] pageBuf = new byte[PageSize];
        private readonly bool[] pageDirty = new bool[PageSize];
        private uint pageBase;
        private uint pageOff;
        private int pageDataCount;
        private bool pageWrapped;
        private byte wrsrVal;

        // Telemetry for twin.py checks.
        private long commands;
        private long bytesRead;
        private long bytesProgrammed;
        private long sectorsErased;
        private long blocksErased;
        private long rejectedOps;
        private long busyPolls;
        private long pageWrapEvents;

        public EmbrSpiNor(
            IMachine machine,
            uint sizeBytes = 4 * 1024 * 1024,
            uint jedecId = 0xEF4016,
            ulong pageProgramUs = 500,
            ulong sectorEraseUs = 2000,
            ulong blockEraseUs = 5000,
            ulong chipEraseUs = 10000)
        {
            if (sizeBytes < SectorSize || sizeBytes > 16 * 1024 * 1024 || (sizeBytes & (sizeBytes - 1)) != 0)
            {
                throw new ArgumentException($"Invalid SPI NOR size {sizeBytes}");
            }
            this.machine = machine;
            this.sizeBytes = sizeBytes;
            this.memory = new byte[sizeBytes];
            this.jedecMfr = (byte)((jedecId >> 16) & 0xFF);
            this.jedecType = (byte)((jedecId >> 8) & 0xFF);
            this.jedecCap = (byte)(jedecId & 0xFF);
            this.pageProgramUs = pageProgramUs;
            this.sectorEraseUs = sectorEraseUs;
            this.blockEraseUs = blockEraseUs;
            this.chipEraseUs = chipEraseUs;
            Reset();
        }

        public void Reset()
        {
            for (var i = 0; i < memory.Length; i++)
            {
                memory[i] = 0xFF;
            }
            csHigh = true;
            wel = false;
            sr1NonVolatile = 0;
            forcedProtect = false;
            busyUntilUs = 0;
            ResetTransaction();
            commands = 0;
            bytesRead = 0;
            bytesProgrammed = 0;
            sectorsErased = 0;
            blocksErased = 0;
            rejectedOps = 0;
            busyPolls = 0;
            pageWrapEvents = 0;
        }

        public void OnGPIO(int number, bool value)
        {
            if (number != PinCs)
            {
                return;
            }
            csGpioWired = true;
            if (csHigh && !value)
            {
                // Falling edge: start new command.
                csHigh = false;
                ResetTransaction();
            }
            else if (!csHigh && value)
            {
                // Rising edge: commit command per W25Q128JV s8.2.
                csHigh = true;
                CommitCommand();
                ResetTransaction();
            }
        }

        public byte Transmit(byte data)
        {
            if (csGpioWired && csHigh)
            {
                this.Log(LogLevel.Error, "SPI clock while CS is high (byte 0x{0:X2} ignored)", data);
                rejectedOps++;
                return 0xFF;
            }

            if (!inCmd)
            {
                inCmd = true;
                opcode = data;
                byteIndex = 0;
                commands++;

                // W25Q128JV s7.1.1: while BUSY=1, only RDSR1 (0x05) is accepted.
                if (IsBusy && opcode != CmdRdsr1)
                {
                    this.Log(LogLevel.Error, "Command 0x{0:X2} rejected while flash is busy (WIP=1)", opcode);
                    rejectedOps++;
                }
                return 0xFF;
            }

            byteIndex++;
            if (opcode == CmdRdsr1)
            {
                var busy = IsBusy;
                if (busy)
                {
                    if (busyPolls == 0)
                    {
                        this.Log(LogLevel.Info, "nor: busy-poll observed");
                    }
                    busyPolls++;
                }
                return (byte)(sr1NonVolatile | (busy ? 0x01 : 0x00) | (wel ? 0x02 : 0x00));
            }

            if (IsBusy)
            {
                return 0xFF;
            }

            switch (opcode)
            {
                case CmdRdid:
                    if (byteIndex == 1)
                    {
                        this.Log(LogLevel.Info, "nor: rdid 0x{0:X2}{1:X2}{2:X2}", jedecMfr, jedecType, jedecCap);
                        return jedecMfr;
                    }
                    if (byteIndex == 2) return jedecType;
                    if (byteIndex == 3) return jedecCap;
                    return 0xFF;

                case CmdRead:
                    if (byteIndex <= 3)
                    {
                        address = (address << 8) | data;
                        return 0xFF;
                    }
                    bytesRead++;
                    return memory[(address++) % sizeBytes];

                case CmdFastRead:
                    if (byteIndex <= 3)
                    {
                        address = (address << 8) | data;
                        return 0xFF;
                    }
                    if (byteIndex == 4)
                    {
                        return 0xFF; // 8 dummy clocks
                    }
                    bytesRead++;
                    return memory[(address++) % sizeBytes];

                case CmdPageProgram:
                    if (byteIndex <= 3)
                    {
                        address = (address << 8) | data;
                        if (byteIndex == 3)
                        {
                            pageBase = address & ~(PageSize - 1);
                            pageOff = address & (PageSize - 1);
                            Array.Clear(pageDirty, 0, pageDirty.Length);
                            pageDataCount = 0;
                            pageWrapped = false;
                        }
                        return 0xFF;
                    }
                    if (pageDataCount >= PageSize)
                    {
                        pageWrapped = true;
                    }
                    var slot = pageOff & (PageSize - 1);
                    pageBuf[slot] = data;
                    pageDirty[slot] = true;
                    pageOff++;
                    pageDataCount++;
                    return 0xFF;

                case CmdSectorErase:
                case CmdBlockErase:
                    if (byteIndex <= 3)
                    {
                        address = (address << 8) | data;
                    }
                    return 0xFF;

                case CmdWriteSr1:
                    if (byteIndex == 1)
                    {
                        wrsrVal = data;
                    }
                    return 0xFF;

                default:
                    return 0xFF;
            }
        }

        public void FinishTransmission()
        {
            if (!csGpioWired)
            {
                CommitCommand();
                ResetTransaction();
            }
        }

        // ==== Monitor helpers ====

        public void SetProtected(bool value) => forcedProtect = value;
        public void SetBusyForUs(ulong us) => busyUntilUs = NowUs + us;
        public long GetCommands() => commands;
        public long GetBytesRead() => bytesRead;
        public long GetBytesProgrammed() => bytesProgrammed;
        public long GetSectorsErased() => sectorsErased;
        public long GetBlocksErased() => blocksErased;
        public long GetRejectedOps() => rejectedOps;
        public long GetBusyPolls() => busyPolls;
        public long GetPageWrapEvents() => pageWrapEvents;
        public byte GetByte(uint addr) => memory[addr % sizeBytes];

        private ulong NowUs => (ulong)machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds;
        private bool IsBusy => NowUs < busyUntilUs;
        private bool IsProtected => forcedProtect || ((sr1NonVolatile & 0x1C) != 0);

        private void ResetTransaction()
        {
            inCmd = false;
            opcode = 0;
            byteIndex = 0;
            address = 0;
            pageDataCount = 0;
            pageWrapped = false;
        }

        private void CommitCommand()
        {
            if (!inCmd || IsBusy)
            {
                return;
            }

            switch (opcode)
            {
                case CmdWren:
                    if (byteIndex != 0)
                    {
                        this.Log(LogLevel.Error, "WREN (0x06) received {0} extra bytes; ignored", byteIndex);
                        rejectedOps++;
                        return;
                    }
                    wel = true;
                    break;

                case CmdWrdi:
                    if (byteIndex != 0)
                    {
                        this.Log(LogLevel.Error, "WRDI (0x04) received {0} extra bytes; ignored", byteIndex);
                        rejectedOps++;
                        return;
                    }
                    wel = false;
                    break;

                case CmdWriteSr1:
                    if (!wel || byteIndex != 1)
                    {
                        this.Log(LogLevel.Error, "WRSR1 (0x01) rejected (wel={0}, bytes={1})", wel, byteIndex);
                        rejectedOps++;
                        return;
                    }
                    sr1NonVolatile = (byte)(wrsrVal & 0xFC);
                    wel = false;
                    busyUntilUs = NowUs + pageProgramUs;
                    break;

                case CmdPageProgram:
                    if (!wel)
                    {
                        this.Log(LogLevel.Error, "Page Program (0x02) rejected: WEL is not set");
                        rejectedOps++;
                        return;
                    }
                    if (byteIndex < 4 || pageDataCount == 0)
                    {
                        this.Log(LogLevel.Error, "Page Program (0x02) rejected: incomplete address/data");
                        rejectedOps++;
                        return;
                    }
                    if (IsProtected)
                    {
                        this.Log(LogLevel.Error, "Page Program (0x02) rejected: flash is write-protected");
                        rejectedOps++;
                        return;
                    }
                    if (pageWrapped)
                    {
                        this.Log(LogLevel.Warning, "Page Program (0x02) at 0x{0:X6} wrapped within 256-byte page", address);
                        pageWrapEvents++;
                    }
                    for (uint i = 0; i < PageSize; i++)
                    {
                        if (pageDirty[i])
                        {
                            // W25Q128JV s8.2.21: programming can only clear bits (1 -> 0).
                            memory[(pageBase + i) % sizeBytes] &= pageBuf[i];
                            bytesProgrammed++;
                        }
                    }
                    wel = false;
                    busyUntilUs = NowUs + pageProgramUs;
                    this.Log(LogLevel.Info, "nor: pp addr=0x{0:X6} len={1} wraps={2}", address, pageDataCount, pageWrapEvents);
                    break;

                case CmdSectorErase:
                    if (!wel || byteIndex != 3)
                    {
                        this.Log(LogLevel.Error, "Sector Erase (0x20) rejected (wel={0}, addrBytes={1})", wel, byteIndex);
                        rejectedOps++;
                        return;
                    }
                    if (IsProtected)
                    {
                        this.Log(LogLevel.Error, "Sector Erase (0x20) rejected: flash is write-protected");
                        rejectedOps++;
                        return;
                    }
                    {
                        var baseAddr = (address & ~(SectorSize - 1)) % sizeBytes;
                        for (uint i = 0; i < SectorSize; i++)
                        {
                            memory[baseAddr + i] = 0xFF;
                        }
                        wel = false;
                        sectorsErased++;
                        busyUntilUs = NowUs + sectorEraseUs;
                        this.Log(LogLevel.Info, "nor: erase4k addr=0x{0:X6}", baseAddr);
                    }
                    break;

                case CmdBlockErase:
                    if (!wel || byteIndex != 3)
                    {
                        this.Log(LogLevel.Error, "Block Erase 64K (0xD8) rejected (wel={0}, addrBytes={1})", wel, byteIndex);
                        rejectedOps++;
                        return;
                    }
                    if (IsProtected)
                    {
                        this.Log(LogLevel.Error, "Block Erase 64K (0xD8) rejected: flash is write-protected");
                        rejectedOps++;
                        return;
                    }
                    {
                        var baseAddr = (address & ~(BlockSize - 1)) % sizeBytes;
                        for (uint i = 0; i < BlockSize; i++)
                        {
                            memory[baseAddr + i] = 0xFF;
                        }
                        wel = false;
                        blocksErased++;
                        busyUntilUs = NowUs + blockEraseUs;
                        this.Log(LogLevel.Info, "nor: erase64k addr=0x{0:X6}", baseAddr);
                    }
                    break;

                case CmdChipErase1:
                case CmdChipErase2:
                    if (!wel || byteIndex != 0 || IsProtected)
                    {
                        this.Log(LogLevel.Error, "Chip Erase (0x{0:X2}) rejected (wel={1}, prot={2})", opcode, wel, IsProtected);
                        rejectedOps++;
                        return;
                    }
                    for (var i = 0; i < memory.Length; i++)
                    {
                        memory[i] = 0xFF;
                    }
                    wel = false;
                    busyUntilUs = NowUs + chipEraseUs;
                    break;
            }
        }
    }
}
