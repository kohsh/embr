// STM32G474CE dual-bank flash controller peripheral model for Renode.
//
// Models RM0440 §3 FLASH registers (KEYR, OPTKEYR, SR, CR, OPTR, WRP1AR..WRP2BR),
// 256 x 2 KB dual-bank pages (CR.BKER + 7-bit CR.PNB), async SR.BSY erase polls,
// write-protection enforcement, and strict 64-bit double-word ECC validation
// (PROGERR/PGSERR on non-0xFFFFFFFFFFFFFFFF target or malformed 64-bit write
// sequence).

using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Logging.Profiling;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.CPU;
using Antmicro.Renode.Peripherals.Memory;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.MTD
{
    public class EmbrStm32G4Flash : IDoubleWordPeripheral, IKnownSize
    {
        public EmbrStm32G4Flash(IMachine machine, MappedMemory flash, CortexM cpu)
        {
            this.machine = machine ?? throw new ArgumentNullException(nameof(machine));
            this.flash = flash ?? throw new ArgumentNullException(nameof(flash));
            this.cpu = cpu ?? throw new ArgumentNullException(nameof(cpu));

            FillErased();
            optionsLoaded = OptionRegisters();
            optionsInFlash = OptionRegisters();
            ResetVolatile();
        }

        public long Size => 0x400;

        public int ErasePolls { get; set; } = 50;

        public void Reset()
        {
            lock (sync)
            {
                ResetVolatile();
                shadowSynced = false;
            }
        }

        /// <summary>
        /// What a power-on reset or CR.OBL_LAUNCH does: the option bytes in flash take effect (RM0440
        /// 3.4.2). Until then the registers only show what was written, and any reset takes them back.
        /// </summary>
        public void LoadOptionBytes()
        {
            lock (sync)
            {
                optionsLoaded = (uint[])optionsInFlash.Clone();
                RestoreOptionRegisters();
            }
        }

        public uint ReadDoubleWord(long offset)
        {
            lock (sync)
            {
                switch (offset)
                {
                    case RegAcr:
                        return acr;
                    case RegSr:
                        if (erasePollsRemaining > 0)
                        {
                            erasePollsRemaining--;
                            if (erasePollsRemaining == 0)
                            {
                                sr &= ~SrBsy;
                                cr &= ~(CrStrt | CrPer | CrMer1 | CrMer2);
                                if ((cr & CrEopie) != 0)
                                {
                                    sr |= SrEop;
                                }
                            }
                        }
                        return sr;
                    case RegCr:
                        return cr;
                    case RegEccr:
                        return eccr;
                    case RegOptr:
                        return optr;
                    case RegPcrop1Sr:
                        return pcrop1Sr;
                    case RegPcrop1Er:
                        return pcrop1Er;
                    case RegWrp1Ar:
                        return wrp1Ar;
                    case RegWrp1Br:
                        return wrp1Br;
                    case RegPcrop2Sr:
                        return pcrop2Sr;
                    case RegPcrop2Er:
                        return pcrop2Er;
                    case RegWrp2Ar:
                        return wrp2Ar;
                    case RegWrp2Br:
                        return wrp2Br;
                    case RegSec1R:
                        return sec1R;
                    case RegSec2R:
                        return sec2R;
                    default:
                        return 0;
                }
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            lock (sync)
            {
                switch (offset)
                {
                    case RegAcr:
                        acr = value;
                        return;

                    case RegPdKeyr:
                        return;

                    case RegKeyr:
                        if ((cr & CrLock) == 0)
                        {
                            return;
                        }
                        if (unlockStage == 0 && value == Key1)
                        {
                            unlockStage = 1;
                        }
                        else if (unlockStage == 1 && value == Key2)
                        {
                            unlockStage = 0;
                            cr &= ~CrLock;
                            if (!shadowSynced)
                            {
                                SyncShadowFromFlash();
                                if (cpu.ExecutedInstructions > 0)
                                {
                                    shadowSynced = true;
                                }
                            }
                            UpdateMemoryAccessHook();
                        }
                        else
                        {
                            unlockStage = 0;
                        }
                        return;

                    case RegOptKeyr:
                        if ((cr & CrOptLock) == 0)
                        {
                            return;
                        }
                        if (optUnlockStage == 0 && value == OptKey1)
                        {
                            optUnlockStage = 1;
                        }
                        else if (optUnlockStage == 1 && value == OptKey2)
                        {
                            optUnlockStage = 0;
                            cr &= ~CrOptLock;
                        }
                        else
                        {
                            optUnlockStage = 0;
                        }
                        return;

                    case RegSr:
                        // Write-1-to-clear status flags (BSY is read-only).
                        sr &= ~(value & SrClearableMask);
                        return;

                    case RegCr:
                        HandleControlWrite(value);
                        return;

                    case RegOptr:
                        if ((cr & CrOptLock) == 0)
                        {
                            optr = value;
                        }
                        return;

                    case RegPcrop1Sr:
                        if ((cr & CrOptLock) == 0) { pcrop1Sr = value; }
                        return;
                    case RegPcrop1Er:
                        if ((cr & CrOptLock) == 0) { pcrop1Er = value; }
                        return;
                    case RegWrp1Ar:
                        if ((cr & CrOptLock) == 0) { wrp1Ar = value; }
                        return;
                    case RegWrp1Br:
                        if ((cr & CrOptLock) == 0) { wrp1Br = value; }
                        return;
                    case RegPcrop2Sr:
                        if ((cr & CrOptLock) == 0) { pcrop2Sr = value; }
                        return;
                    case RegPcrop2Er:
                        if ((cr & CrOptLock) == 0) { pcrop2Er = value; }
                        return;
                    case RegWrp2Ar:
                        if ((cr & CrOptLock) == 0) { wrp2Ar = value; }
                        return;
                    case RegWrp2Br:
                        if ((cr & CrOptLock) == 0) { wrp2Br = value; }
                        return;
                    case RegSec1R:
                        if ((cr & CrOptLock) == 0) { sec1R = value; }
                        return;
                    case RegSec2R:
                        if ((cr & CrOptLock) == 0) { sec2R = value; }
                        return;
                    default:
                        return;
                }
            }
        }

        private void ResetVolatile()
        {
            acr = 0x00000600;
            sr = 0;
            cr = CrLock | CrOptLock;
            eccr = 0;
            unlockStage = 0;
            optUnlockStage = 0;
            erasePollsRemaining = 0;
            pendingMask = 0;
            pendingBase = 0;
            pendingLow = 0;
            pendingHigh = 0;
            memoryHookDisarmGen++;
            memoryHookDisarmScheduled = false;
            SetMemoryAccessHook(false);
            RestoreOptionRegisters();
        }

        private uint[] OptionRegisters()
        {
            return new[]
            {
                optr, pcrop1Sr, pcrop1Er, wrp1Ar, wrp1Br, pcrop2Sr, pcrop2Er, wrp2Ar, wrp2Br, sec1R, sec2R,
            };
        }

        private void RestoreOptionRegisters()
        {
            optr = optionsLoaded[0];
            pcrop1Sr = optionsLoaded[1];
            pcrop1Er = optionsLoaded[2];
            wrp1Ar = optionsLoaded[3];
            wrp1Br = optionsLoaded[4];
            pcrop2Sr = optionsLoaded[5];
            pcrop2Er = optionsLoaded[6];
            wrp2Ar = optionsLoaded[7];
            wrp2Br = optionsLoaded[8];
            sec1R = optionsLoaded[9];
            sec2R = optionsLoaded[10];
        }

        private void UpdateMemoryAccessHook()
        {
            bool unlocked = (cr & CrLock) == 0;
            if (unlocked)
            {
                memoryHookDisarmGen++;
                SetMemoryAccessHook(true);
                return;
            }
            if (!memoryHookEnabled)
            {
                return;
            }
            if (cpu.ExecutedInstructions == 0)
            {
                memoryHookDisarmGen++;
                memoryHookDisarmScheduled = false;
                SetMemoryAccessHook(false);
                return;
            }
            // Short virtual-time debounce (200 us): keeps the hook armed across the
            // 32 back-to-back double-words of a 256-byte WRITE chunk (~30x fewer JIT
            // flushes), then disarms before LCD redraw / USB wait so normal execution
            // pays zero memory-hook overhead.
            uint gen = ++memoryHookDisarmGen;
            if (!memoryHookDisarmScheduled)
            {
                memoryHookDisarmScheduled = true;
                machine.ScheduleAction(
                    TimeInterval.FromMicroseconds(MemoryHookDisarmDelayUs),
                    _ => DisarmMemoryAccessHookIfIdle(gen));
            }
        }

        private void DisarmMemoryAccessHookIfIdle(uint gen)
        {
            lock (sync)
            {
                memoryHookDisarmScheduled = false;
                if (!memoryHookEnabled || (cr & CrLock) == 0)
                {
                    return;
                }
                if (gen != memoryHookDisarmGen)
                {
                    // Another unlock/lock burst finished while this timer was pending;
                    // reschedule once for a quiet window after the latest lock.
                    uint latestGen = memoryHookDisarmGen;
                    memoryHookDisarmScheduled = true;
                    machine.ScheduleAction(
                        TimeInterval.FromMicroseconds(MemoryHookDisarmDelayUs),
                        _ => DisarmMemoryAccessHookIfIdle(latestGen));
                    return;
                }
                SetMemoryAccessHook(false);
            }
        }

        private void SetMemoryAccessHook(bool enable)
        {
            if (enable == memoryHookEnabled)
            {
                return;
            }
            memoryHookEnabled = enable;
            if (enable)
            {
                cpu.SetHookAtMemoryAccess(OnMemoryAccess);
            }
            else
            {
                cpu.SetHookAtMemoryAccess(null);
            }
        }

        private void FillErased()
        {
            for (int i = 0; i < FlashSize; i++)
            {
                shadow[i] = 0xFF;
            }
            for (long off = 0; off < FlashSize; off += 4)
            {
                flash.WriteDoubleWord(off, 0xFFFFFFFF);
            }
        }

        private void SyncShadowFromFlash()
        {
            byte[] data = flash.ReadBytes(0, FlashSize);
            Buffer.BlockCopy(data, 0, shadow, 0, FlashSize);
        }

        private void HandleControlWrite(uint value)
        {
            bool wasPg = (cr & CrPg) != 0;
            bool wasOptLock = (cr & CrOptLock) != 0;

            if ((cr & CrLock) != 0)
            {
                return;
            }

            // Software can re-lock CR.LOCK or CR.OPTLOCK, or keep OPTLOCK cleared
            // only via OPTKEYR.
            uint newCr = value;
            if (wasOptLock)
            {
                newCr |= CrOptLock;
            }
            if ((newCr & CrPg) == 0 && wasPg && pendingMask != 0)
            {
                // Firmware disabled PG before finishing the 64-bit double-word pair.
                this.Log(LogLevel.Warning,
                    "ECC PGSERR: FLASH_CR.PG cleared with incomplete double-word at 0x{0:X8}",
                    FlashBase + pendingBase);
                RestoreFlashDoubleWordFromShadow(pendingBase);
                sr |= SrPgserr | SrProgerr;
                pendingMask = 0;
            }

            cr = newCr;
            UpdateMemoryAccessHook();

            if ((cr & CrOptStrt) != 0)
            {
                if ((cr & CrOptLock) != 0)
                {
                    sr |= SrPgserr;
                }
                else
                {
                    optionsInFlash = OptionRegisters();
                    this.Log(LogLevel.Info,
                        "Option bytes committed: OPTR=0x{0:X8} WRP1AR=0x{1:X8} WRP2AR=0x{2:X8}",
                        optr, wrp1Ar, wrp2Ar);
                }
                cr &= ~CrOptStrt;
            }

            if ((cr & CrOblLaunch) != 0)
            {
                cr &= ~CrOblLaunch;
                if ((cr & CrOptLock) == 0)
                {
                    LoadOptionBytes();
                    machine.RequestReset();
                    return;
                }
            }

            if ((cr & CrStrt) == 0)
            {
                return;
            }

            if ((sr & SrErrorMask) != 0)
            {
                this.Log(LogLevel.Warning,
                    "Flash operation rejected: prior error flags SR=0x{0:X8}", sr);
                sr |= SrPgserr;
                cr &= ~CrStrt;
                return;
            }

            if ((cr & CrPer) != 0)
            {
                int bank = (cr & CrBker) != 0 ? 1 : 0;
                int pageInBank = (int)((cr >> 3) & 0x7F);
                int globalPage = bank * PagesPerBank + pageInBank;
                if (!EraseSinglePage(globalPage))
                {
                    cr &= ~CrStrt;
                    return;
                }
                StartAsyncErase();
            }
            else if ((cr & (CrMer1 | CrMer2)) != 0)
            {
                if (IsAnyPageWriteProtected((cr & CrMer1) != 0, (cr & CrMer2) != 0))
                {
                    this.Log(LogLevel.Warning, "Mass erase refused: a page is write-protected");
                    sr |= SrWrperr;
                    cr &= ~CrStrt;
                    return;
                }
                if ((cr & CrMer1) != 0)
                {
                    for (int p = 0; p < PagesPerBank; p++)
                    {
                        EraseSinglePage(p);
                    }
                }
                if ((cr & CrMer2) != 0)
                {
                    for (int p = PagesPerBank; p < TotalPages; p++)
                    {
                        EraseSinglePage(p);
                    }
                }
                StartAsyncErase();
            }
            else
            {
                cr &= ~CrStrt;
            }
        }

        private void StartAsyncErase()
        {
            sr |= SrBsy;
            erasePollsRemaining = Math.Max(1, ErasePolls);
        }

        private bool EraseSinglePage(int globalPage)
        {
            if (globalPage < 0 || globalPage >= TotalPages)
            {
                sr |= SrPgaerr;
                return false;
            }

            if (IsPageWriteProtected(globalPage))
            {
                this.Log(LogLevel.Warning,
                    "Write-protect violation on page {0}", globalPage);
                sr |= SrWrperr;
                return false;
            }

            uint baseOff = (uint)(globalPage * PageSize);
            for (uint off = 0; off < PageSize; off += 4)
            {
                uint addr = baseOff + off;
                shadow[addr + 0] = 0xFF;
                shadow[addr + 1] = 0xFF;
                shadow[addr + 2] = 0xFF;
                shadow[addr + 3] = 0xFF;
                flash.WriteDoubleWord(addr, 0xFFFFFFFF);
            }

            int bank = globalPage >= PagesPerBank ? 2 : 1;
            int bankPage = globalPage % PagesPerBank;
            this.Log(LogLevel.Info, "Erased sector {0} (bank {1}, page {2})",
                globalPage, bank, bankPage);
            return true;
        }

        private bool IsPageWriteProtected(int globalPage)
        {
            if (globalPage < PagesPerBank)
            {
                return InWrpRange(globalPage, optionsLoaded[3]) || InWrpRange(globalPage, optionsLoaded[4]);
            }
            int bank2Page = globalPage - PagesPerBank;
            return InWrpRange(bank2Page, optionsLoaded[7]) || InWrpRange(bank2Page, optionsLoaded[8]);
        }

        private bool IsAnyPageWriteProtected(bool bank1, bool bank2)
        {
            for (int page = 0; page < TotalPages; page++)
            {
                if ((page < PagesPerBank ? bank1 : bank2) && IsPageWriteProtected(page))
                {
                    return true;
                }
            }
            return false;
        }

        private static bool InWrpRange(int pageInBank, uint wrpReg)
        {
            int start = (int)(wrpReg & 0x7F);
            int end = (int)((wrpReg >> 16) & 0x7F);
            return start <= end && pageInBank >= start && pageInBank <= end;
        }

        private void OnMemoryAccess(
            ulong virtualPC,
            MemoryOperation operation,
            ulong virtualAddress,
            ulong physicalAddress,
            uint width,
            ulong value)
        {
            if (operation != MemoryOperation.MemoryWrite)
            {
                return;
            }
            if (virtualAddress < FlashBase || virtualAddress >= FlashBase + FlashSize)
            {
                return;
            }

            lock (sync)
            {
                uint offset = (uint)(virtualAddress - FlashBase);
                int page = (int)(offset / PageSize);

                if ((cr & CrPg) == 0 || (cr & CrLock) != 0)
                {
                    this.Log(LogLevel.Warning,
                        "ECC PGSERR: CPU write at 0x{0:X8} (pc=0x{1:X8}) while PG=0",
                        virtualAddress, virtualPC);
                    RestoreFlashRangeFromShadow(offset, width);
                    sr |= SrPgserr | SrProgerr;
                    pendingMask = 0;
                    return;
                }

                if ((sr & SrErrorMask) != 0)
                {
                    this.Log(LogLevel.Warning,
                        "ECC PGSERR: CPU write at 0x{0:X8} while error flags SR=0x{1:X8} set",
                        virtualAddress, sr);
                    RestoreFlashRangeFromShadow(offset, width);
                    sr |= SrPgserr;
                    pendingMask = 0;
                    return;
                }

                if (IsPageWriteProtected(page))
                {
                    this.Log(LogLevel.Warning,
                        "WRPERR: CPU write to protected page {0} at 0x{1:X8}",
                        page, virtualAddress);
                    RestoreFlashRangeFromShadow(offset, width);
                    sr |= SrWrperr;
                    pendingMask = 0;
                    return;
                }

                if (width == 8)
                {
                    if ((offset & 7U) != 0 || pendingMask != 0)
                    {
                        this.Log(LogLevel.Warning,
                            "ECC PGSERR/PGAERR: unaligned or out-of-sequence 64-bit write at 0x{0:X8}",
                            virtualAddress);
                        if (pendingMask != 0)
                        {
                            RestoreFlashDoubleWordFromShadow(pendingBase);
                        }
                        RestoreFlashRangeFromShadow(offset, width);
                        sr |= ((offset & 7U) != 0 ? SrPgaerr : 0) | SrPgserr | SrProgerr;
                        pendingMask = 0;
                        return;
                    }

                    CommitDoubleWord(offset, (uint)value, (uint)(value >> 32));
                    return;
                }

                if (width != 4 || (offset & 3U) != 0)
                {
                    this.Log(LogLevel.Warning,
                        "ECC SIZERR/PGAERR: invalid flash write width={0} at 0x{1:X8}",
                        width, virtualAddress);
                    if (pendingMask != 0)
                    {
                        RestoreFlashDoubleWordFromShadow(pendingBase);
                    }
                    RestoreFlashRangeFromShadow(offset, width);
                    sr |= SrSizerr | SrPgaerr | SrPgserr | SrProgerr;
                    pendingMask = 0;
                    return;
                }

                uint dwBase = offset & ~7U;
                int halfBit = (offset & 4U) == 0 ? 1 : 2;
                uint wordVal = (uint)value;

                if (pendingMask == 0)
                {
                    // Latch the first 32-bit half and hold backing flash unchanged
                    // until the companion 32-bit half completes the 64-bit ECC line.
                    pendingBase = dwBase;
                    pendingMask = halfBit;
                    if (halfBit == 1)
                    {
                        pendingLow = wordVal;
                    }
                    else
                    {
                        pendingHigh = wordVal;
                    }
                    RestoreFlashWordFromShadow(offset);
                    return;
                }

                if (dwBase != pendingBase || (pendingMask & halfBit) != 0)
                {
                    this.Log(LogLevel.Warning,
                        "ECC PGSERR: out-of-sequence 32-bit write at 0x{0:X8} (expected companion for 0x{1:X8})",
                        virtualAddress, FlashBase + pendingBase);
                    RestoreFlashDoubleWordFromShadow(pendingBase);
                    RestoreFlashWordFromShadow(offset);
                    sr |= SrPgserr | SrProgerr;
                    pendingMask = 0;
                    return;
                }

                if (halfBit == 1)
                {
                    pendingLow = wordVal;
                }
                else
                {
                    pendingHigh = wordVal;
                }
                pendingMask = 0;
                CommitDoubleWord(dwBase, pendingLow, pendingHigh);
            }
        }

        private void CommitDoubleWord(uint dwBase, uint low, uint high)
        {
            ulong existing = ReadShadowDoubleWord64(dwBase);
            if (existing != 0xFFFFFFFFFFFFFFFFUL)
            {
                this.Log(LogLevel.Warning,
                    "ECC PROGERR/PGSERR: double-word at 0x{0:X8} is not erased (existing=0x{1:X16})",
                    FlashBase + dwBase, existing);
                RestoreFlashDoubleWordFromShadow(dwBase);
                sr |= SrProgerr | SrPgserr;
                return;
            }

            WriteShadowWord(dwBase, low);
            WriteShadowWord(dwBase + 4, high);
            flash.WriteDoubleWord(dwBase, low);
            flash.WriteDoubleWord(dwBase + 4, high);
            if ((cr & CrEopie) != 0)
            {
                sr |= SrEop;
            }
        }

        private ulong ReadShadowDoubleWord64(uint off)
        {
            ulong lo = ReadShadowWord(off);
            ulong hi = ReadShadowWord(off + 4);
            return lo | (hi << 32);
        }

        private uint ReadShadowWord(uint off)
        {
            return (uint)shadow[off]
                | ((uint)shadow[off + 1] << 8)
                | ((uint)shadow[off + 2] << 16)
                | ((uint)shadow[off + 3] << 24);
        }

        private void WriteShadowWord(uint off, uint word)
        {
            shadow[off + 0] = (byte)(word & 0xFF);
            shadow[off + 1] = (byte)((word >> 8) & 0xFF);
            shadow[off + 2] = (byte)((word >> 16) & 0xFF);
            shadow[off + 3] = (byte)((word >> 24) & 0xFF);
        }

        private void RestoreFlashWordFromShadow(uint wordOffset)
        {
            uint aligned = wordOffset & ~3U;
            if (aligned + 4 <= FlashSize)
            {
                flash.WriteDoubleWord(aligned, ReadShadowWord(aligned));
            }
        }

        private void RestoreFlashDoubleWordFromShadow(uint dwBase)
        {
            if (dwBase + 8 <= FlashSize)
            {
                flash.WriteDoubleWord(dwBase, ReadShadowWord(dwBase));
                flash.WriteDoubleWord(dwBase + 4, ReadShadowWord(dwBase + 4));
            }
        }

        private void RestoreFlashRangeFromShadow(uint offset, uint width)
        {
            uint start = offset & ~3U;
            uint end = Math.Min((uint)FlashSize, (offset + Math.Max(1U, width) + 3U) & ~3U);
            for (uint off = start; off < end; off += 4)
            {
                flash.WriteDoubleWord(off, ReadShadowWord(off));
            }
        }

        private const uint FlashBase = 0x08000000;
        private const int FlashSize = 512 * 1024;
        private const int PageSize = 2048;
        private const int PagesPerBank = 128;
        private const int TotalPages = 256;
        private const ulong MemoryHookDisarmDelayUs = 200;

        private const long RegAcr = 0x00;
        private const long RegPdKeyr = 0x04;
        private const long RegKeyr = 0x08;
        private const long RegOptKeyr = 0x0C;
        private const long RegSr = 0x10;
        private const long RegCr = 0x14;
        private const long RegEccr = 0x18;
        private const long RegOptr = 0x20;
        private const long RegPcrop1Sr = 0x24;
        private const long RegPcrop1Er = 0x28;
        private const long RegWrp1Ar = 0x2C;
        private const long RegWrp1Br = 0x30;
        private const long RegPcrop2Sr = 0x44;
        private const long RegPcrop2Er = 0x48;
        private const long RegWrp2Ar = 0x4C;
        private const long RegWrp2Br = 0x50;
        private const long RegSec1R = 0x70;
        private const long RegSec2R = 0x74;

        private const uint Key1 = 0x45670123;
        private const uint Key2 = 0xCDEF89AB;
        private const uint OptKey1 = 0x08192A3B;
        private const uint OptKey2 = 0x4C5D6E7F;

        private const uint SrEop = 1U << 0;
        private const uint SrOperr = 1U << 1;
        private const uint SrProgerr = 1U << 3;
        private const uint SrWrperr = 1U << 4;
        private const uint SrPgaerr = 1U << 5;
        private const uint SrSizerr = 1U << 6;
        private const uint SrPgserr = 1U << 7;
        private const uint SrMiserr = 1U << 8;
        private const uint SrFasterr = 1U << 9;
        private const uint SrRderr = 1U << 14;
        private const uint SrOptverr = 1U << 15;
        private const uint SrBsy = 1U << 16;
        private const uint SrErrorMask =
            SrOperr | SrProgerr | SrWrperr | SrPgaerr | SrSizerr |
            SrPgserr | SrMiserr | SrFasterr | SrRderr | SrOptverr;
        private const uint SrClearableMask = SrEop | SrErrorMask;

        private const uint CrPg = 1U << 0;
        private const uint CrPer = 1U << 1;
        private const uint CrMer1 = 1U << 2;
        private const uint CrBker = 1U << 11;
        private const uint CrMer2 = 1U << 15;
        private const uint CrStrt = 1U << 16;
        private const uint CrOptStrt = 1U << 17;
        private const uint CrEopie = 1U << 24;
        private const uint CrOblLaunch = 1U << 27;
        private const uint CrOptLock = 1U << 30;
        private const uint CrLock = 1U << 31;

        private readonly IMachine machine;
        private readonly MappedMemory flash;
        private readonly CortexM cpu;
        private readonly object sync = new object();
        private readonly byte[] shadow = new byte[FlashSize];

        // OptionRegisters(): what is in force, and what the next load brings.
        private uint[] optionsLoaded;
        private uint[] optionsInFlash;

        private uint acr;
        private uint sr;
        private uint cr;
        private uint eccr;
        private uint optr = 0xFFEFF8AA;
        private uint pcrop1Sr = 0x0000FFFF;
        private uint pcrop1Er = 0x00000000;
        private uint wrp1Ar = 0x000000FF;
        private uint wrp1Br = 0x000000FF;
        private uint pcrop2Sr = 0x0000FFFF;
        private uint pcrop2Er = 0x00000000;
        private uint wrp2Ar = 0x000000FF;
        private uint wrp2Br = 0x000000FF;
        private uint sec1R = 0x00000000;
        private uint sec2R = 0x00000000;

        private int unlockStage;
        private int optUnlockStage;
        private int erasePollsRemaining;
        private bool shadowSynced;
        private bool memoryHookEnabled;
        private bool memoryHookDisarmScheduled;
        private uint memoryHookDisarmGen;

        private uint pendingBase;
        private int pendingMask;
        private uint pendingLow;
        private uint pendingHigh;
    }
}
