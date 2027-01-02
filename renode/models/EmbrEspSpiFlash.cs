//
// Embr ESP twins: the ESP32-P4/-S3 SPI0/SPI1 memory controller + SPI NOR flash + flash MMU.
//
// Mapped at SPI0 (0x5008C000, 0x1000) and SPI1 (0x5008D000, 0x1000) as one
// 0x2000 block. SPI1 executes legacy command bits and user (USR) commands
// against a NOR flash image (erase sets 0xFF; program only clears bits;
// page program wraps in its 256-byte page; erase/program need WREN). SPI0
// holds the flash MMU (1024 x 64 KB entries over 0x40000000): mapping an
// entry copies its flash page into the XIP window memory, which is what the
// CPU executes from; flash changes refresh mapped pages.
//
using System;
using System.Collections.Generic;
using System.IO;
using System.Threading;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.CPU;
using Antmicro.Renode.Peripherals.Memory;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class EmbrEspSpiFlash : IDoubleWordPeripheral, IKnownSize
    {
        // spi0Offset / spi1Offset: where SPI0 and SPI1 sit in the 0x2000 block
        // (P4: SPI0 first; S3: SPI1 at 0x60002000, then SPI0). mmuFormat: "p4"
        // (entries behind SPI0's MMU_ITEM_INDEX/CONTENT, valid bit 12, 11-bit
        // page) or "s3" (EmbrEspMmuTable maps the table; invalid bit 14,
        // PSRAM bit 15, 14-bit page).
        public EmbrEspSpiFlash(IMachine machine, MappedMemory xip, long flashSize = 0x1000000, uint jedecId = 0xEF4018,
            long spi0Offset = 0x0, long spi1Offset = 0x1000, uint mmuEntries = 1024, string mmuFormat = "p4")
        {
            this.machine = machine;
            this.xip = xip;
            Spi0Base = spi0Offset;
            Spi1Base = spi1Offset;
            MmuEntries = mmuEntries;
            s3Mmu = mmuFormat == "s3";
            this.flashSize = flashSize;
            this.jedecId = jedecId;
            flash = new byte[flashSize];
            for(var i = 0; i < flash.Length; i++)
            {
                flash[i] = 0xFF;
            }
            regs = new uint[0x2000 / 4];
            mmu = new uint[MmuEntries];
            ClearMmu();
        }

        public long Size => 0x2000;

        public uint ReadMmuEntry(uint idx)
        {
            return idx < MmuEntries ? mmu[idx] : 0U;
        }

        public void WriteMmuEntry(uint idx, uint value)
        {
            if(idx < MmuEntries)
            {
                mmu[idx] = value;
                MapEntry(idx);
            }
        }

        public void LoadImage(string path, long offset = 0)
        {
            var data = File.ReadAllBytes(path);
            Array.Copy(data, 0, flash, offset, Math.Min(data.Length, flash.Length - offset));
            RefreshMapped(0, flash.Length);
            this.Log(LogLevel.Info, "flash: loaded {0} bytes from {1} at 0x{2:X}", data.Length, path, offset);
        }

        public void SaveImage(string path)
        {
            File.WriteAllBytes(path, flash);
        }

        public byte ReadFlashByte(long address)
        {
            return flash[address];
        }

        // Arm a one-shot machine reset when a page program writes @p address
        // (a flash offset in [0, flashSize)). Off until armed.
        public void ResetOnProgram(long address)
        {
            Interlocked.Exchange(ref resetOnProgramAddress, address);
        }

        public void ClearResetOnProgram()
        {
            Interlocked.Exchange(ref resetOnProgramAddress, -1);
        }

        // Where each app in the partition table at @p partitionTable starts: its image's entry.
        public IEnumerable<ulong> AppEntries(long partitionTable)
        {
            for(var e = 0; e < 95; e++)
            {
                var entry = partitionTable + 32 * e;
                if(entry + 32 > flash.Length || flash[entry] != 0xAA || flash[entry + 1] != 0x50)
                {
                    yield break;
                }
                var image = (long)BitConverter.ToUInt32(flash, (int)entry + 4);
                if(flash[entry + 2] == 0x00 && image + 8 <= flash.Length && flash[image] == 0xE9)   // an app, with an image
                {
                    yield return BitConverter.ToUInt32(flash, (int)image + 4);
                }
            }
        }

        public void ForceBits(long offset, uint mask)
        {
            forceSet[offset] = (forceSet.TryGetValue(offset, out var m) ? m : 0U) | mask;
        }

        public void ClearOnWrite(long offset, uint mask)
        {
            clearOnWrite[offset] = (clearOnWrite.TryGetValue(offset, out var m) ? m : 0U) | mask;
        }

        public uint ReadDoubleWord(long offset)
        {
            uint v;
            if(offset == Spi0Base + MmuContent)
            {
                v = mmu[mmuIndex % MmuEntries];
            }
            else if(offset == Spi0Base + MmuIndex)
            {
                v = mmuIndex;
            }
            else
            {
                v = regs[offset / 4];
            }
            if(forceSet.TryGetValue(offset, out var m))
            {
                v |= m;
            }
            return v;
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            if(offset == Spi0Base + MmuIndex)
            {
                mmuIndex = value;
                return;
            }
            if(offset == Spi0Base + MmuContent)
            {
                var idx = mmuIndex % MmuEntries;
                mmu[idx] = value;
                MapEntry(idx);
                return;
            }
            if(clearOnWrite.TryGetValue(offset, out var cm))
            {
                value &= ~cm;
            }
            regs[offset / 4] = value;
            if(offset == Spi1Base + Cmd && value != 0)
            {
                ExecuteSpi1(value);
                regs[offset / 4] = 0;
            }
        }

        public void Reset()
        {
            // Flash and the MMU survive a reset like the chip's flash does;
            // the MMU is reprogrammed by the ROM and bootloader, so clear it.
            Array.Clear(regs, 0, regs.Length);
            ClearMmu();
            mmuIndex = 0;
            writeEnabled = false;
            status = 0;
        }

        private void ExecuteSpi1(uint cmd)
        {
            var addr = regs[(Spi1Base + Addr) / 4];
            if((cmd & CmdUsr) != 0)
            {
                ExecuteUser();
                return;
            }
            if((cmd & CmdWren) != 0)
            {
                writeEnabled = true;
            }
            else if((cmd & CmdWrdi) != 0)
            {
                writeEnabled = false;
            }
            else if((cmd & CmdRdsr) != 0)
            {
                regs[(Spi1Base + RdStatus) / 4] = (regs[(Spi1Base + RdStatus) / 4] & 0xFFFF0000U) | StatusValue();
            }
            else if((cmd & CmdRdid) != 0)
            {
                regs[(Spi1Base + W0) / 4] = ToFlashIdWord();
            }
            else if((cmd & CmdPp) != 0)
            {
                // Native page program (spi_flash_hal_program_page): the
                // address in bits 23:0, the byte count in 31:24, the data in
                // W0..W15.
                var length = (int)(addr >> 24);
                var data = new byte[length];
                for(var i = 0; i < length; i++)
                {
                    var word = regs[(Spi1Base + W0) / 4 + i / 4];
                    data[i] = (byte)(word >> (8 * (i % 4)));
                }
                Program(addr & 0xFFFFFF, data);
            }
            else if((cmd & CmdSe) != 0)
            {
                Erase(addr & 0xFFFFFF, 0x1000);
            }
            else if((cmd & CmdBe) != 0)
            {
                Erase(addr & 0xFFFFFF, 0x10000);
            }
            else if((cmd & CmdCe) != 0)
            {
                Erase(0, (uint)flashSize);
            }
            else if((cmd & CmdWrsr) != 0)
            {
                writeEnabled = false;
            }
            else if((cmd & (CmdRes | CmdDp | CmdHpm | CmdPe)) != 0)
            {
                // Power modes: nothing to model.
            }
            else
            {
                this.Log(LogLevel.Warning, "spi1: unhandled CMD 0x{0:X8}", cmd);
            }
        }

        private void ExecuteUser()
        {
            var user = regs[(Spi1Base + User) / 4];
            var user1 = regs[(Spi1Base + User1) / 4];
            var user2 = regs[(Spi1Base + User2) / 4];
            var addrValue = regs[(Spi1Base + Addr) / 4];
            int opcode = -1;
            if((user & UsrCommand) != 0)
            {
                var bits = (int)((user2 >> 28) & 0xF) + 1;
                opcode = (int)(user2 & 0xFFFF);
                if(bits <= 8)
                {
                    opcode &= 0xFF;
                }
            }
            long address = 0;
            var addrBits = 0;
            if((user & UsrAddr) != 0)
            {
                addrBits = (int)((user1 >> 26) & 0x3F) + 1;
                address = addrBits >= 32 ? addrValue : (addrValue & ((1L << addrBits) - 1));
            }
            var mosiBytes = (user & UsrMosi) != 0 ? (int)(((regs[(Spi1Base + MosiDlen) / 4] & 0x3FF) + 1 + 7) / 8) : 0;
            var misoBytes = (user & UsrMiso) != 0 ? (int)(((regs[(Spi1Base + MisoDlen) / 4] & 0x3FF) + 1 + 7) / 8) : 0;
            var tx = new byte[mosiBytes];
            for(var i = 0; i < mosiBytes; i++)
            {
                tx[i] = (byte)(regs[(Spi1Base + W0) / 4 + i / 4] >> (8 * (i % 4)));
            }
            // The flash sees one bit stream: an address phase shorter than the
            // opcode's address continues into the data phase. ESP-IDF sends
            // an ESP32-S3 erase that way (spi_flash_hal_common_command: the
            // high address bits as the address, the low byte as MOSI data,
            // so that the PMS check applies).
            var wantBits = AddressBits(opcode);
            if(wantBits > 0 && addrBits > 0 && addrBits < wantBits && (wantBits - addrBits) % 8 == 0
               && tx.Length >= (wantBits - addrBits) / 8)
            {
                var extra = (wantBits - addrBits) / 8;
                for(var i = 0; i < extra; i++)
                {
                    address = (address << 8) | tx[i];
                }
                var rest = new byte[tx.Length - extra];
                Array.Copy(tx, extra, rest, 0, rest.Length);
                tx = rest;
            }
            var rx = new byte[misoBytes];
            switch(opcode)
            {
            case 0x03: case 0x0B: case 0x3B: case 0xBB: case 0x6B: case 0xEB:
            case 0x13: case 0x0C: case 0x3C: case 0xBC: case 0x6C: case 0xEC:
                for(var i = 0; i < misoBytes; i++)
                {
                    rx[i] = flash[(address + i) % flashSize];
                }
                break;
            case 0x02: case 0x12: case 0x32: case 0x34:
                Program(address, tx);
                break;
            case 0x20: case 0x21:
                Erase((uint)address, 0x1000);
                break;
            case 0x52:
                Erase((uint)address, 0x8000);
                break;
            case 0xD8: case 0xDC:
                Erase((uint)address, 0x10000);
                break;
            case 0x60: case 0xC7:
                Erase(0, (uint)flashSize);
                break;
            case 0x06:
                writeEnabled = true;
                break;
            case 0x04:
                writeEnabled = false;
                break;
            case 0x05:
                Fill(rx, (byte)StatusValue());
                break;
            case 0x35: case 0x15:
                Fill(rx, 0x02);   // SR2: QE set
                break;
            case 0x01: case 0x31: case 0x11:
                writeEnabled = false;
                break;
            case 0x9F:
                for(var i = 0; i < misoBytes; i++)
                {
                    rx[i] = i < 3 ? (byte)(jedecId >> (8 * (2 - i))) : (byte)0;
                }
                break;
            case 0xAB: case 0xB9: case 0x66: case 0x99: case 0xFF: case 0x50: case 0x7A: case 0x75: case 0xB0: case 0x30:
                break;
            case 0x5A:
                // SFDP: none (drivers fall back to the generic chip).
                Fill(rx, 0xFF);
                break;
            case 0x4B:
                for(var i = 0; i < misoBytes; i++)
                {
                    rx[i] = (byte)(0xE5 + i);
                }
                break;
            case -1:
                // No command phase: with SPI_MEM_FASTRD_MODE the controller
                // sends the read opcode of the configured mode itself (the
                // mask ROM's esp_rom_spiflash_read in DIO, whose 28-bit
                // address phase is 24 address bits and 4 mode bits).
                if((user & UsrAddr) != 0 && misoBytes > 0)
                {
                    for(var i = 0; i < misoBytes; i++)
                    {
                        rx[i] = flash[((address & 0xFFFFFF) + i) % flashSize];
                    }
                }
                break;
            default:
                this.Log(LogLevel.Warning, "spi1: unhandled flash opcode 0x{0:X2} (addr 0x{1:X}, mosi {2}, miso {3})", opcode, address, mosiBytes, misoBytes);
                break;
            }
            for(var i = 0; i < misoBytes; i += 4)
            {
                uint w = 0;
                for(var b = 0; b < 4 && i + b < misoBytes; b++)
                {
                    w |= (uint)rx[i + b] << (8 * b);
                }
                regs[(Spi1Base + W0) / 4 + i / 4] = w;
            }
        }

        // The address width of the opcodes that take one: 32 bits for the
        // 4-byte-address forms, 24 for the rest, 0 for none.
        private static int AddressBits(int opcode)
        {
            switch(opcode)
            {
            case 0x13: case 0x0C: case 0x3C: case 0xBC: case 0x6C: case 0xEC:
            case 0x12: case 0x34: case 0x21: case 0xDC:
                return 32;
            case 0x03: case 0x0B: case 0x3B: case 0xBB: case 0x6B: case 0xEB:
            case 0x02: case 0x32: case 0x20: case 0x52: case 0xD8:
                return 24;
            default:
                return 0;
            }
        }

        private static void Fill(byte[] buf, byte value)
        {
            for(var i = 0; i < buf.Length; i++)
            {
                buf[i] = value;
            }
        }

        private uint StatusValue()
        {
            return writeEnabled ? 0x02U : 0x00U;
        }

        private uint ToFlashIdWord()
        {
            return ((jedecId >> 16) & 0xFF) | (((jedecId >> 8) & 0xFF) << 8) | ((jedecId & 0xFF) << 16);
        }

        private void Program(long address, byte[] data)
        {
            if(!writeEnabled)
            {
                this.Log(LogLevel.Error, "flash: page program at 0x{0:X} without WREN ignored", address);
                return;
            }
            if(address < 0 || address >= flashSize)
            {
                this.Log(LogLevel.Error, "flash: page program out of range at 0x{0:X}", address);
                writeEnabled = false;
                return;
            }
            var pageBase = address & ~0xFFL;
            var target = Interlocked.Read(ref resetOnProgramAddress);
            var hitReset = false;
            for(var i = 0; i < data.Length; i++)
            {
                var a = pageBase + ((address - pageBase + i) & 0xFF);
                flash[a] &= data[i];
                if(target >= 0 && a == target)
                {
                    hitReset = true;
                }
            }
            writeEnabled = false;
            RefreshMapped(pageBase, 0x100);
            if(hitReset)
            {
                Interlocked.Exchange(ref resetOnProgramAddress, -1);
                this.Log(LogLevel.Info, "flash: reset on program at 0x{0:X}", target);
                machine.RequestReset();
            }
        }

        private void Erase(uint address, uint size)
        {
            if(!writeEnabled)
            {
                this.Log(LogLevel.Error, "flash: erase at 0x{0:X} without WREN ignored", address);
                return;
            }
            if((address & (size - 1)) != 0 || address + (long)size > flashSize)
            {
                this.Log(LogLevel.Error, "flash: erase of 0x{0:X} bytes at unaligned or out-of-range 0x{1:X} refused", size, address);
                writeEnabled = false;
                return;
            }
            for(var i = 0L; i < size; i++)
            {
                flash[address + i] = 0xFF;
            }
            writeEnabled = false;
            RefreshMapped(address, size);
            // The boot E2E counts erases by this line (as on the other flash twins).
            for(var sector = address / 0x1000; sector < (address + size) / 0x1000; sector++)
            {
                this.Log(LogLevel.Info, "Erased sector {0}", sector);
            }
        }

        private void MapEntry(uint idx)
        {
            var value = mmu[idx];
            if(MapsFlash(value))
            {
                var src = (long)(value & MmuPageMask) * PageSize;
                if(src + PageSize <= flashSize)
                {
                    xip.WriteBytes((long)idx * PageSize, flash, (int)src, PageSize);
                    return;
                }
            }
            xip.WriteBytes((long)idx * PageSize, ZeroPage, 0, PageSize);
        }

        private void RefreshMapped(long start, long length)
        {
            if(length <= 0)
            {
                return;
            }
            var end = start + length;
            for(uint idx = 0; idx < MmuEntries; idx++)
            {
                var value = mmu[idx];
                if(!MapsFlash(value))
                {
                    continue;
                }
                var src = (long)(value & MmuPageMask) * PageSize;
                var srcEnd = src + PageSize;
                if(src < end && start < srcEnd && srcEnd <= flashSize)
                {
                    var ovStart = Math.Max(src, start);
                    var ovEnd = Math.Min(srcEnd, end);
                    xip.WriteBytes((long)idx * PageSize + (ovStart - src), flash, (int)ovStart, (int)(ovEnd - ovStart));
                }
            }
        }

        private readonly long Spi0Base;
        private readonly long Spi1Base;
        private const long Cmd = 0x00;
        private const long Addr = 0x04;
        private const long User = 0x18;
        private const long User1 = 0x1C;
        private const long User2 = 0x20;
        private const long MosiDlen = 0x24;
        private const long MisoDlen = 0x28;
        private const long RdStatus = 0x2C;
        private const long W0 = 0x58;
        private const long MmuContent = 0x37C;
        private const long MmuIndex = 0x380;

        private const uint CmdRead = 1U << 31;
        private const uint CmdWren = 1U << 30;
        private const uint CmdWrdi = 1U << 29;
        private const uint CmdRdid = 1U << 28;
        private const uint CmdRdsr = 1U << 27;
        private const uint CmdWrsr = 1U << 26;
        private const uint CmdPp = 1U << 25;
        private const uint CmdSe = 1U << 24;
        private const uint CmdBe = 1U << 23;
        private const uint CmdCe = 1U << 22;
        private const uint CmdDp = 1U << 21;
        private const uint CmdRes = 1U << 20;
        private const uint CmdHpm = 1U << 19;
        private const uint CmdUsr = 1U << 18;
        private const uint CmdPe = 1U << 17;

        private const uint UsrCommand = 1U << 31;
        private const uint UsrAddr = 1U << 30;
        private const uint UsrMiso = 1U << 28;
        private const uint UsrMosi = 1U << 27;

        private readonly uint MmuEntries;
        private readonly bool s3Mmu;
        private const int PageSize = 0x10000;
        private static readonly byte[] ZeroPage = new byte[PageSize];
        // An S3 entry of 0 maps page 0: reset leaves every entry invalid.
        private void ClearMmu()
        {
            for(var i = 0; i < mmu.Length; i++)
            {
                mmu[i] = s3Mmu ? (1U << 14) : 0U;
            }
        }

        private uint MmuPageMask => s3Mmu ? 0x3FFFU : 0x7FFU;

        private bool MapsFlash(uint value)
        {
            return s3Mmu
                ? (value & (1U << 14)) == 0 && (value & (1U << 15)) == 0
                : (value & (1U << 12)) != 0 && (value & (1U << 10)) == 0;
        }

        private readonly IMachine machine;
        private readonly MappedMemory xip;
        private readonly long flashSize;
        private readonly uint jedecId;
        private readonly byte[] flash;
        private readonly uint[] regs;
        private readonly uint[] mmu;
        private readonly Dictionary<long, uint> forceSet = new Dictionary<long, uint>();
        private readonly Dictionary<long, uint> clearOnWrite = new Dictionary<long, uint>();
        private uint mmuIndex;
        private bool writeEnabled;
        private uint status;
        private long resetOnProgramAddress = -1;
    }

    // The ESP32-S3's flash MMU table (DR_REG_MMU_TABLE, 0x600C5000): one
    // word per 64 KB page of the cache windows, kept by the flash twin.
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class EmbrEspMmuTable : IDoubleWordPeripheral, IKnownSize
    {
        public EmbrEspMmuTable(IMachine machine, EmbrEspSpiFlash flash, long size = 0x800)
        {
            this.flash = flash;
            this.size = size;
        }

        public long Size => size;

        public uint ReadDoubleWord(long offset)
        {
            return flash.ReadMmuEntry((uint)(offset / 4));
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            flash.WriteMmuEntry((uint)(offset / 4), value);
        }

        public void Reset()
        {
        }

        private readonly EmbrEspSpiFlash flash;
        private readonly long size;
    }

    // The ROM and ESP-IDF's second-stage bootloader print their log, and the CPU waits for each byte
    // at the baud rate: most of a short program's time in the twin. So from each start of the chip
    // until an app's first instruction, each byte goes out at once. The bootloader waits until all
    // are out before it starts the app, so the app finds the UART as on the chip, only sooner; from
    // its first instruction on, each byte takes its time again. The chip's model calls Start()
    // when the first core starts at its reset vector.
    //
    // Each start hooks the entries of the apps in the flash at that moment, and removes the
    // hooks of the start before: an update may have put another app in a slot. An app the
    // bootloader doesn't start is harmless: its entry is never reached, or is reached as code
    // of the app that does start, which only turns the real timing on sooner. Nothing depends
    // on the switch: if no app starts, the log stays quick, and only its timing differs.
    public sealed class EmbrEspQuickBootLog
    {
        public EmbrEspQuickBootLog(ICPUWithHooks core0, EmbrEspSpiFlash flash, long partitionTable, EmbrUartLine console)
        {
            this.core0 = core0;
            this.flash = flash;
            this.partitionTable = partitionTable;
            this.console = console;
            hook = (cpu, pc) => console.Instant = false;
        }

        // The entries hooked now, for tests.
        public string Entries => string.Join(" ", System.Linq.Enumerable.Select(hooked, e => $"0x{e:X8}"));

        public void Start()
        {
            foreach(var entry in hooked)
            {
                core0.RemoveHook(entry, hook);
            }
            hooked.Clear();
            console.Instant = true;
            foreach(var entry in flash.AppEntries(partitionTable))
            {
                if(!hooked.Contains(entry))
                {
                    hooked.Add(entry);
                    core0.AddHook(entry, hook);
                }
            }
        }

        private readonly ICPUWithHooks core0;
        private readonly EmbrEspSpiFlash flash;
        private readonly long partitionTable;
        private readonly EmbrUartLine console;
        private readonly CpuAddressHook hook;
        private readonly List<ulong> hooked = new List<ulong>();
    }
}
