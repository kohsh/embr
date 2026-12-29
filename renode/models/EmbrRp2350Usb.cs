// RP2350 USB Full-Speed Device Controller (`usbctrl_hw` at 0x50110000 +
// 4 KB `usbctrl_dpram` at 0x50100000) peripheral model for Renode.
//
// Supports RP2350 4-way atomic register aliases (+0x1000 XOR, +0x2000 SET,
// +0x3000 CLR), bare-metal `boot_port_rp2350` (`usb_cdc.c`), HAL `hal_rp2350`
// (`usb_pcd.c`), and delegates host enumeration and CDC bulk traffic to
// EmbrUsbHostServer.

using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Memory;
using Antmicro.Renode.Peripherals.Miscellaneous;

namespace Antmicro.Renode.Peripherals.USB
{
    public class EmbrRp2350Usb :
        IDoubleWordPeripheral,
        IWordPeripheral,
        IBytePeripheral,
        IKnownSize,
        IEmbrUsbHostDevice,
        IDisposable
    {
        private const int NumEps = 16;

        private const long RegDevAddrCtrl = 0x00;
        private const long RegMainCtrl = 0x40;
        private const long RegSofWr = 0x44;
        private const long RegSofRd = 0x48;
        private const long RegSieCtrl = 0x4C;
        private const long RegSieStatus = 0x50;
        private const long RegIntEpCtrl = 0x54;
        private const long RegBufStatus = 0x58;
        private const long RegBufCpuShouldHandle = 0x5C;
        private const long RegEpAbort = 0x60;
        private const long RegEpAbortDone = 0x64;
        private const long RegEpStallArm = 0x68;
        private const long RegNakPoll = 0x6C;
        private const long RegEpStatusStallNak = 0x70;
        private const long RegUsbMuxing = 0x74;
        private const long RegUsbPwr = 0x78;
        private const long RegIntr = 0x8C;
        private const long RegInte = 0x90;
        private const long RegIntf = 0x94;
        private const long RegInts = 0x98;

        private const uint MainCtrlControllerEn = 1U << 0;
        private const uint SieCtrlPullupEn = 1U << 16;

        private const uint SieStatusSuspended = 1U << 4;
        private const uint SieStatusResume = 1U << 11;
        private const uint SieStatusConnected = 1U << 16;
        private const uint SieStatusSetupRec = 1U << 17;
        private const uint SieStatusBusReset = 1U << 19;

        private const uint IntsBuffStatus = 1U << 4;
        private const uint IntsBusReset = 1U << 12;
        private const uint IntsDevSuspend = 1U << 14;
        private const uint IntsDevResume = 1U << 15;
        private const uint IntsSetupReq = 1U << 16;

        private const uint BufCtrlLenMask = 0x03FFU;
        private const uint BufCtrlAvail = 1U << 10;
        private const uint BufCtrlStall = 1U << 11;
        private const uint BufCtrlFull = 1U << 15;

        private const uint EpCtrlEnable = 1U << 31;

        private readonly IMachine machine;
        private readonly ArrayMemory dpram;
        private readonly object sync = new object();
        private readonly EmbrUsbHostServer hostServer;

        private uint devAddrCtrl;
        private uint mainCtrl;
        private uint sieCtrl;
        private uint sieStatus;
        private uint intEpCtrl;
        private uint bufStatus;
        private uint epAbort;
        private uint epAbortDone;
        private uint epStallArm;
        private uint nakPoll;
        private uint usbMuxing;
        private uint usbPwr;
        private uint inte;
        private uint intf;

        public EmbrRp2350Usb(
            IMachine machine,
            ArrayMemory dpram,
            ulong resetCauseAddress = 0x4010002C,
            ulong ramBase = 0x20000000,
            uint ramSize = 0x82000)
        {
            this.machine = machine ?? throw new ArgumentNullException(nameof(machine));
            this.dpram = dpram ?? throw new ArgumentNullException(nameof(dpram));
            IRQ = new GPIO();
            hostServer = new EmbrUsbHostServer(machine, this, this, sync)
            {
                ResetCauseAddress = resetCauseAddress,
                RamBase = ramBase,
                RamSize = ramSize,
                ResetCausePin = 0x00040000,   // POWMAN_CHIP_RESET_HAD_RUN_LOW_BITS
                ResetCausePower = 0x00030000, // POWMAN_CHIP_RESET_HAD_POR_BITS | HAD_BOR_BITS
            };
            Reset();
        }

        public GPIO IRQ { get; }
        public long Size => 0x4000;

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
                devAddrCtrl = 0;
                mainCtrl = 0;
                sieCtrl = 0;
                sieStatus = 0;
                intEpCtrl = 0;
                bufStatus = 0;
                epAbort = 0;
                epAbortDone = 0;
                epStallArm = 0;
                nakPoll = 0;
                usbMuxing = 0;
                usbPwr = 0;
                inte = 0;
                intf = 0;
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
            long regOff = offset & 0xFFFL;
            lock (sync)
            {
                switch (regOff)
                {
                    case RegDevAddrCtrl: return devAddrCtrl;
                    case RegMainCtrl: return mainCtrl;
                    case RegSofRd: return 0U;
                    case RegSieCtrl: return sieCtrl;
                    case RegSieStatus: return sieStatus;
                    case RegIntEpCtrl: return intEpCtrl;
                    case RegBufStatus: return bufStatus;
                    case RegBufCpuShouldHandle: return 0U;
                    case RegEpAbort: return epAbort;
                    case RegEpAbortDone: return epAbortDone;
                    case RegEpStallArm: return epStallArm;
                    case RegNakPoll: return nakPoll;
                    case RegEpStatusStallNak: return 0U;
                    case RegUsbMuxing: return usbMuxing;
                    case RegUsbPwr: return usbPwr;
                    case RegIntr: return ComputeIntr();
                    case RegInte: return inte;
                    case RegIntf: return intf;
                    case RegInts: return (ComputeIntr() | intf) & inte;
                    default: return 0U;
                }
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            long alias = (offset >> 12) & 0x3L;
            long regOff = offset & 0xFFFL;

            lock (sync)
            {
                switch (regOff)
                {
                    case RegDevAddrCtrl:
                        devAddrCtrl = ApplyAlias(devAddrCtrl, alias, value) & 0x7FU;
                        return;
                    case RegMainCtrl:
                        mainCtrl = ApplyAlias(mainCtrl, alias, value);
                        hostServer.StartTicking();
                        return;
                    case RegSofWr:
                        return;
                    case RegSieCtrl:
                        sieCtrl = ApplyAlias(sieCtrl, alias, value);
                        hostServer.StartTicking();
                        return;
                    case RegSieStatus:
                        if (alias == 0 || alias == 3)
                        {
                            sieStatus &= ~value;
                        }
                        else
                        {
                            sieStatus = ApplyAlias(sieStatus, alias, value);
                        }
                        UpdateInterrupts();
                        return;
                    case RegIntEpCtrl:
                        intEpCtrl = ApplyAlias(intEpCtrl, alias, value);
                        return;
                    case RegBufStatus:
                        if (alias == 0 || alias == 3)
                        {
                            bufStatus &= ~value;
                        }
                        else
                        {
                            bufStatus = ApplyAlias(bufStatus, alias, value);
                        }
                        UpdateInterrupts();
                        return;
                    case RegEpAbort:
                        epAbort = ApplyAlias(epAbort, alias, value);
                        epAbortDone |= epAbort;
                        return;
                    case RegEpAbortDone:
                        epAbortDone &= ~value;
                        return;
                    case RegEpStallArm:
                        epStallArm = ApplyAlias(epStallArm, alias, value);
                        return;
                    case RegNakPoll:
                        nakPoll = ApplyAlias(nakPoll, alias, value);
                        return;
                    case RegUsbMuxing:
                        usbMuxing = ApplyAlias(usbMuxing, alias, value);
                        return;
                    case RegUsbPwr:
                        usbPwr = ApplyAlias(usbPwr, alias, value);
                        return;
                    case RegInte:
                        inte = ApplyAlias(inte, alias, value);
                        UpdateInterrupts();
                        return;
                    case RegIntf:
                        intf = ApplyAlias(intf, alias, value);
                        UpdateInterrupts();
                        return;
                }
            }
        }

        public ushort ReadWord(long offset)
        {
            uint w = ReadDoubleWord(offset & ~3L);
            return (ushort)((w >> (int)((offset & 2L) * 8)) & 0xFFFFU);
        }

        public void WriteWord(long offset, ushort value)
        {
            uint cur = ReadDoubleWord(offset & ~3L);
            int shift = (int)((offset & 2L) * 8);
            uint mask = 0xFFFFU << shift;
            WriteDoubleWord(offset & ~3L, (cur & ~mask) | ((uint)value << shift));
        }

        public byte ReadByte(long offset)
        {
            uint w = ReadDoubleWord(offset & ~3L);
            return (byte)((w >> (int)((offset & 3L) * 8)) & 0xFFU);
        }

        public void WriteByte(long offset, byte value)
        {
            uint cur = ReadDoubleWord(offset & ~3L);
            int shift = (int)((offset & 3L) * 8);
            uint mask = 0xFFU << shift;
            WriteDoubleWord(offset & ~3L, (cur & ~mask) | ((uint)value << shift));
        }

        public bool IsDeviceAttachedByFirmware()
        {
            return (mainCtrl & MainCtrlControllerEn) != 0 &&
                   (sieCtrl & SieCtrlPullupEn) != 0;
        }

        public bool HasPendingRxForFirmware()
        {
            return (sieStatus & SieStatusSetupRec) != 0 ||
                   (bufStatus & ((1U << 1) | (1U << 3))) != 0;
        }

        public bool IsEp0Stalled()
        {
            uint inCtrl = ReadDpram32(0x080);
            uint outCtrl = ReadDpram32(0x084);
            return (inCtrl & BufCtrlStall) != 0 || (outCtrl & BufCtrlStall) != 0;
        }

        public bool IsEp0OutArmed()
        {
            uint outCtrl = ReadDpram32(0x084);
            return (outCtrl & BufCtrlAvail) != 0;
        }

        public bool IsDataOutArmed(out uint maxBytes)
        {
            uint epCtrl = ReadDpram32(0x008 + (DataOutEndpoint - 1) * 8 + 4);
            uint outCtrl = ReadDpram32(0x080 + DataOutEndpoint * 8 + 4);
            maxBytes = outCtrl & BufCtrlLenMask;
            if (maxBytes == 0)
            {
                maxBytes = (uint)BulkMaxPacketSize;
            }
            return (epCtrl & EpCtrlEnable) != 0 && (outCtrl & BufCtrlAvail) != 0;
        }

        public void OnHostBusReset()
        {
            devAddrCtrl = 0;
            bufStatus = 0;
            sieStatus = (sieStatus & ~(SieStatusSuspended | SieStatusResume)) |
                        SieStatusBusReset | SieStatusConnected;
            UpdateInterrupts();
        }

        public void OnHostSuspend()
        {
            sieStatus |= SieStatusSuspended;
            UpdateInterrupts();
        }

        public void OnHostWakeup()
        {
            sieStatus = (sieStatus & ~SieStatusSuspended) | SieStatusResume;
            UpdateInterrupts();
        }

        public void OnHostSetup(byte[] setup)
        {
            for (int i = 0; i < setup.Length && i < 8; i++)
            {
                dpram.WriteByte(i, setup[i]);
            }
            sieStatus |= SieStatusSetupRec;
            UpdateInterrupts();
        }

        public void OnHostOutData(int ep, byte[] data)
        {
            if (ep < 0 || ep >= NumEps)
            {
                return;
            }
            uint bufOff = (ep == 0)
                ? 0x0100U
                : (ReadDpram32(0x008 + (ep - 1) * 8 + 4) & 0x0FFFU);
            for (int i = 0; i < data.Length; i++)
            {
                dpram.WriteByte((bufOff + (uint)i) & 0x0FFFU, data[i]);
            }
            int ctrlOff = 0x080 + ep * 8 + 4;
            uint cur = ReadDpram32(ctrlOff);
            uint updated = (cur & ~(BufCtrlAvail | BufCtrlLenMask)) |
                           BufCtrlFull |
                           ((uint)data.Length & BufCtrlLenMask);
            WriteDpram32(ctrlOff, updated);
            bufStatus |= 1U << (ep * 2 + 1);
            UpdateInterrupts();
        }

        public void OnHostOutZlp(int ep)
        {
            OnHostOutData(ep, Array.Empty<byte>());
        }

        public void TryFlushDeviceInEndpoints()
        {
            bool changed = false;

            for (int ep = 0; ep < 3; ep++)
            {
                int ctrlOff = 0x080 + ep * 8;
                uint ctrl = ReadDpram32(ctrlOff);
                if ((ctrl & BufCtrlAvail) == 0)
                {
                    continue;
                }

                int len = (int)(ctrl & BufCtrlLenMask);
                byte[] payload = len > 0 ? new byte[len] : Array.Empty<byte>();
                if (len > 0)
                {
                    uint bufOff = (ep == 0)
                        ? 0x0100U
                        : (ReadDpram32(0x008 + (ep - 1) * 8) & 0x0FFFU);
                    for (int i = 0; i < len; i++)
                    {
                        payload[i] = dpram.ReadByte((bufOff + (uint)i) & 0x0FFFU);
                    }
                }

                WriteDpram32(ctrlOff, ctrl & ~(BufCtrlAvail | BufCtrlFull));
                bufStatus |= 1U << (ep * 2);
                changed = true;

                if (ep == 0)
                {
                    hostServer.NotifyEp0In(payload);
                }
                else if (ep == 1 && payload.Length > 0)
                {
                    hostServer.SendToHost(payload);
                }
            }

            if (changed)
            {
                UpdateInterrupts();
            }
        }

        public void UpdateInterrupts()
        {
            uint ints = (ComputeIntr() | intf) & inte;
            IRQ.Set(ints != 0);
        }

        private uint ComputeIntr()
        {
            uint v = 0;
            if (bufStatus != 0) v |= IntsBuffStatus;
            if ((sieStatus & SieStatusBusReset) != 0) v |= IntsBusReset;
            if ((sieStatus & SieStatusSuspended) != 0) v |= IntsDevSuspend;
            if ((sieStatus & SieStatusResume) != 0) v |= IntsDevResume;
            if ((sieStatus & SieStatusSetupRec) != 0) v |= IntsSetupReq;
            return v;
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

        private uint ReadDpram32(long offset)
        {
            long a = offset & 0x0FFCL;
            return (uint)dpram.ReadByte(a)
                | ((uint)dpram.ReadByte(a + 1) << 8)
                | ((uint)dpram.ReadByte(a + 2) << 16)
                | ((uint)dpram.ReadByte(a + 3) << 24);
        }

        private void WriteDpram32(long offset, uint val)
        {
            long a = offset & 0x0FFCL;
            dpram.WriteByte(a, (byte)(val & 0xFFU));
            dpram.WriteByte(a + 1, (byte)((val >> 8) & 0xFFU));
            dpram.WriteByte(a + 2, (byte)((val >> 16) & 0xFFU));
            dpram.WriteByte(a + 3, (byte)((val >> 24) & 0xFFU));
        }
    }
}
