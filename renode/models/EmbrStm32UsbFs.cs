// STM32G4 RM0440 §48 USB_FS device controller peripheral model for Renode.
//
// Exposes the register block at 0x40005C00 (EP0R..EP7R, CNTR, ISTR, FNR, DADDR,
// BTABLE, LPMCSR, BCDR) paired with the 1 KB packed-16-bit Packet Memory Area
// (PMA SRAM at 0x40006000, PMA_ACCESS = 1) and delegates host enumeration and
// CDC bulk traffic to EmbrUsbHostServer.

using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Memory;
using Antmicro.Renode.Peripherals.Miscellaneous;

namespace Antmicro.Renode.Peripherals.USB
{
    public class EmbrStm32UsbFs :
        IDoubleWordPeripheral,
        IWordPeripheral,
        IKnownSize,
        IEmbrUsbHostDevice,
        IDisposable
    {
        public EmbrStm32UsbFs(
            IMachine machine,
            ArrayMemory pma,
            ulong resetCauseAddress = 0x60000004,
            ulong ramBase = 0x20000000,
            uint ramSize = 0x20000)
        {
            this.machine = machine ?? throw new ArgumentNullException(nameof(machine));
            this.pma = pma ?? throw new ArgumentNullException(nameof(pma));
            IRQ = new GPIO();
            hostServer = new EmbrUsbHostServer(machine, this, this, sync)
            {
                ResetCauseAddress = resetCauseAddress,
                RamBase = ramBase,
                RamSize = ramSize,
            };
            Reset();
        }

        public GPIO IRQ { get; }

        public long Size => 0x400;

        public int Ep0MaxPacketSize => 64;
        public int DataOutEndpoint => 1;
        public int BulkMaxPacketSize => 64;

        public void StartSockets(int dataPort, int commandPort)
        {
            hostServer.StartSockets(dataPort, commandPort);
        }

        // The ports listened on (EmbrUsbHostServer): 0 for none.
        public int DataPort => hostServer.DataPort;
        public int CommandPort => hostServer.CommandPort;

        public void StartTicking()
        {
            hostServer.StartTicking();
        }

        public void Reset()
        {
            lock (sync)
            {
                Array.Clear(epRegs, 0, epRegs.Length);
                cntr = CntrFres | CntrPdwn;
                istrSticky = 0;
                fnr = 0;
                daddr = 0;
                btable = 0;
                lpmcsr = 0;
                bcdr = 0;
                hostServer.Reset();
                UpdateInterrupts();
            }
        }

        public void Dispose()
        {
            hostServer.Dispose();
        }

        public uint ReadDoubleWord(long offset)
        {
            return ReadWord(offset);
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            WriteWord(offset, (ushort)value);
        }

        public ushort ReadWord(long offset)
        {
            lock (sync)
            {
                if ((offset & 2L) != 0)
                {
                    return 0;
                }

                if (offset >= 0x00 && offset <= 0x1C)
                {
                    int ep = (int)(offset >> 2);
                    return epRegs[ep];
                }

                switch (offset)
                {
                    case RegCntr:
                        return cntr;
                    case RegIstr:
                        return ComputeIstr();
                    case RegFnr:
                        return fnr;
                    case RegDaddr:
                        return daddr;
                    case RegBtable:
                        return btable;
                    case RegLpmcsr:
                        return lpmcsr;
                    case RegBcdr:
                        return bcdr;
                    default:
                        return 0;
                }
            }
        }

        public void WriteWord(long offset, ushort value)
        {
            lock (sync)
            {
                if ((offset & 2L) != 0)
                {
                    return;
                }

                if (offset >= 0x00 && offset <= 0x1C)
                {
                    int ep = (int)(offset >> 2);
                    WriteEpReg(ep, value);
                    UpdateInterrupts();
                    return;
                }

                switch (offset)
                {
                    case RegCntr:
                        cntr = value;
                        hostServer.StartTicking();
                        UpdateInterrupts();
                        return;

                    case RegIstr:
                        // Bits 15..8 except CTR (read-only HW mirror) are rc_w0.
                        istrSticky &= (ushort)(value | IstrCtr);
                        UpdateInterrupts();
                        return;

                    case RegFnr:
                        return;

                    case RegDaddr:
                        daddr = (ushort)(value & 0x00FF);
                        return;

                    case RegBtable:
                        btable = (ushort)(value & 0xFFF8);
                        return;

                    case RegLpmcsr:
                        lpmcsr = value;
                        return;

                    case RegBcdr:
                        bcdr = (ushort)((value & BcdrRwMask) | (bcdr & ~BcdrRwMask));
                        hostServer.StartTicking();
                        return;

                    default:
                        return;
                }
            }
        }

        public bool IsDeviceAttachedByFirmware()
        {
            return (bcdr & BcdrDppu) != 0 && (cntr & (CntrPdwn | CntrFres)) == 0;
        }

        public bool HasPendingRxForFirmware()
        {
            return (epRegs[0] & EpCtrRx) != 0 || (epRegs[1] & EpCtrRx) != 0;
        }

        public bool IsEp0Stalled()
        {
            return (epRegs[0] & EpStatTxMask) == EpTxStall ||
                   (epRegs[0] & EpStatRxMask) == EpRxStall;
        }

        public bool IsEp0OutArmed()
        {
            return (epRegs[0] & EpCtrRx) == 0 &&
                   (epRegs[0] & EpStatRxMask) == EpRxValid;
        }

        public bool IsDataOutArmed(out uint maxBytes)
        {
            maxBytes = (uint)BulkMaxPacketSize;
            return (epRegs[1] & EpCtrRx) == 0 &&
                   (epRegs[1] & EpStatRxMask) == EpRxValid;
        }

        public void OnHostBusReset()
        {
            Array.Clear(epRegs, 0, epRegs.Length);
            daddr = 0;
            btable = 0;
            istrSticky = (ushort)((istrSticky & ~(IstrSusp | IstrWkup)) | IstrReset);
            UpdateInterrupts();
        }

        public void OnHostSuspend()
        {
            istrSticky |= IstrSusp;
            UpdateInterrupts();
        }

        public void OnHostWakeup()
        {
            istrSticky |= IstrWkup;
            UpdateInterrupts();
        }

        public void OnHostSetup(byte[] setup)
        {
            ushort addrRx = ReadPmaWord((uint)(btable + 4));
            WritePmaBytes(addrRx, setup, 0, setup.Length);
            WritePmaCountRx(0, (ushort)setup.Length);

            ushort cur = epRegs[0];
            cur = (ushort)((cur & ~EpStatRxMask) | EpRxNak | EpCtrRx | EpSetup);
            epRegs[0] = cur;
            UpdateInterrupts();
        }

        public void OnHostOutData(int ep, byte[] data)
        {
            if (ep < 0 || ep >= epRegs.Length)
            {
                return;
            }
            ushort addrRx = ReadPmaWord((uint)(btable + ep * 8 + 4));
            if (data.Length > 0)
            {
                WritePmaBytes(addrRx, data, 0, data.Length);
            }
            WritePmaCountRx(ep, (ushort)data.Length);

            ushort cur = epRegs[ep];
            if (ep == 0)
            {
                cur &= unchecked((ushort)~EpSetup);
            }
            cur = (ushort)((cur & ~EpStatRxMask) | EpRxNak | EpCtrRx);
            epRegs[ep] = cur;
            UpdateInterrupts();
        }

        public void OnHostOutZlp(int ep)
        {
            OnHostOutData(ep, Array.Empty<byte>());
        }

        public void TryFlushDeviceInEndpoints()
        {
            bool changed = false;

            if ((epRegs[0] & EpCtrTx) == 0 && (epRegs[0] & EpStatTxMask) == EpTxValid)
            {
                byte[] payload = ReadTxPacketFromPma(0);
                epRegs[0] = (ushort)((epRegs[0] & ~EpStatTxMask) | EpTxNak | EpCtrTx);
                epRegs[0] ^= EpDtogTx;
                changed = true;
                hostServer.NotifyEp0In(payload);
            }

            if ((epRegs[1] & EpCtrTx) == 0 && (epRegs[1] & EpStatTxMask) == EpTxValid)
            {
                byte[] payload = ReadTxPacketFromPma(1);
                epRegs[1] = (ushort)((epRegs[1] & ~EpStatTxMask) | EpTxNak | EpCtrTx);
                epRegs[1] ^= EpDtogTx;
                changed = true;
                if (payload.Length > 0)
                {
                    hostServer.SendToHost(payload);
                }
            }

            if ((epRegs[2] & EpCtrTx) == 0 && (epRegs[2] & EpStatTxMask) == EpTxValid)
            {
                epRegs[2] = (ushort)((epRegs[2] & ~EpStatTxMask) | EpTxNak | EpCtrTx);
                epRegs[2] ^= EpDtogTx;
                changed = true;
            }

            if (changed)
            {
                UpdateInterrupts();
            }
        }

        public void UpdateInterrupts()
        {
            ushort istr = ComputeIstr();
            bool active = (istr & cntr & 0xFF00U) != 0 && (cntr & CntrPdwn) == 0;
            IRQ.Set(active);
        }

        private void WriteEpReg(int ep, ushort val)
        {
            ushort cur = epRegs[ep];
            ushort next = (ushort)(
                (cur & EpSetup)
                | (val & EpRwMask)
                | ((cur ^ val) & EpToggleMask)
                | (cur & val & EpRcW0Mask));
            epRegs[ep] = next;
        }

        private ushort ComputeIstr()
        {
            ushort v = (ushort)(istrSticky & 0x7F00U);
            for (int ep = 0; ep < epRegs.Length; ep++)
            {
                ushort r = epRegs[ep];
                if ((r & EpCtrRx) != 0)
                {
                    v |= (ushort)(IstrCtr | IstrDir | (ep & 0x0F));
                    return v;
                }
                if ((r & EpCtrTx) != 0)
                {
                    v |= (ushort)(IstrCtr | (ep & 0x0F));
                    return v;
                }
            }
            return v;
        }

        private byte[] ReadTxPacketFromPma(int ep)
        {
            uint entryOff = (uint)(btable + ep * 8);
            ushort addrTx = ReadPmaWord(entryOff);
            int len = ReadPmaWord(entryOff + 2) & 0x03FF;
            if (len == 0)
            {
                return Array.Empty<byte>();
            }
            byte[] buf = new byte[len];
            for (int i = 0; i < len; i++)
            {
                uint addr = (uint)((addrTx + i) & 0x03FF);
                buf[i] = pma.ReadByte(addr);
            }
            return buf;
        }

        private void WritePmaBytes(ushort pmaAddr, byte[] src, int offset, int count)
        {
            for (int i = 0; i < count; i++)
            {
                uint addr = (uint)((pmaAddr + i) & 0x03FF);
                pma.WriteByte(addr, src[offset + i]);
            }
        }

        private void WritePmaCountRx(int ep, ushort count)
        {
            uint off = (uint)(btable + ep * 8 + 6);
            ushort cur = ReadPmaWord(off);
            ushort updated = (ushort)((cur & 0xFC00) | (count & 0x03FF));
            WritePmaWord(off, updated);
        }

        private ushort ReadPmaWord(uint off)
        {
            uint a = off & 0x03FEU;
            return (ushort)(pma.ReadByte(a) | (pma.ReadByte(a + 1) << 8));
        }

        private void WritePmaWord(uint off, ushort val)
        {
            uint a = off & 0x03FEU;
            pma.WriteByte(a, (byte)(val & 0xFF));
            pma.WriteByte(a + 1, (byte)(val >> 8));
        }

        private const long RegCntr = 0x40;
        private const long RegIstr = 0x44;
        private const long RegFnr = 0x48;
        private const long RegDaddr = 0x4C;
        private const long RegBtable = 0x50;
        private const long RegLpmcsr = 0x54;
        private const long RegBcdr = 0x58;

        private const ushort EpCtrRx = 0x8000;
        private const ushort EpDtogRx = 0x4000;
        private const ushort EpStatRxMask = 0x3000;
        private const ushort EpRxStall = 0x1000;
        private const ushort EpRxNak = 0x2000;
        private const ushort EpRxValid = 0x3000;
        private const ushort EpSetup = 0x0800;
        private const ushort EpCtrTx = 0x0080;
        private const ushort EpDtogTx = 0x0040;
        private const ushort EpStatTxMask = 0x0030;
        private const ushort EpTxStall = 0x0010;
        private const ushort EpTxNak = 0x0020;
        private const ushort EpTxValid = 0x0030;
        private const ushort EpRwMask = 0x070F;
        private const ushort EpToggleMask = 0x7070;
        private const ushort EpRcW0Mask = 0x8080;

        private const ushort CntrPdwn = 0x0002;
        private const ushort CntrFres = 0x0001;

        private const ushort IstrCtr = 0x8000;
        private const ushort IstrWkup = 0x1000;
        private const ushort IstrSusp = 0x0800;
        private const ushort IstrReset = 0x0400;
        private const ushort IstrDir = 0x0010;

        private const ushort BcdrDppu = 0x8000;
        private const ushort BcdrRwMask = 0x800F;

        private readonly IMachine machine;
        private readonly ArrayMemory pma;
        private readonly object sync = new object();
        private readonly EmbrUsbHostServer hostServer;

        private readonly ushort[] epRegs = new ushort[8];
        private ushort cntr;
        private ushort istrSticky;
        private ushort fnr;
        private ushort daddr;
        private ushort btable;
        private ushort lpmcsr;
        private ushort bcdr;
    }
}
