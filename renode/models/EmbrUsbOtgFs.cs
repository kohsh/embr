//
// EmbrUsbOtgFs.cs — Custom Renode peripheral emulating the Synopsys DWC2
// USB OTG_FS device controller (STM32F4, ESP32-P4, ESP32-S3) on top of
// EmbrUsbHostServer.cs.
//
// Parameterized by ResetCauseAddress / RamBase / RamSize (defaulting to
// STM32F4: 0x60000004, 0x20000000, 0x20000) so the same DWC2 peripheral model
// runs across STM32F4 and ESP32-P4/S3 boards.
//
using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrUsbOtgFs : IDoubleWordPeripheral, IKnownSize, IDisposable, IEmbrUsbHostDevice
    {
        public long Size => 0x40000;
        public GPIO IRQ { get; } = new GPIO();

        // ==== Register offsets and bits (RM0383 §22 / Synopsys DWC2) ====
        private const long GAHBCFG = 0x008, GRSTCTL = 0x010;
        private const long GINTSTS = 0x014, GINTMSK = 0x018, GRXSTSR = 0x01C;
        private const long GRXSTSP = 0x020, CID = 0x03C, SNPSID = 0x040;
        private const long DCTL = 0x804, DSTS = 0x808;
        private const long DIEPMSK = 0x810, DOEPMSK = 0x814, DAINT = 0x818;
        private const long DAINTMSK = 0x81C, DIEPEMPMSK = 0x834;
        private const long InEpBase = 0x900, OutEpBase = 0xB00, EpStride = 0x20;
        private const long EpCtl = 0x00, EpInt = 0x08, EpTsiz = 0x10, DTXFSTS = 0x18;
        private const long FifoBase = 0x1000, FifoStride = 0x1000, FifoEnd = 0x20000;

        private const uint GintCmod = 1u << 0, GintRxflvl = 1u << 4;
        private const uint GintUsbsusp = 1u << 11, GintUsbrst = 1u << 12;
        private const uint GintEnumdne = 1u << 13, GintIepint = 1u << 18;
        private const uint GintOepint = 1u << 19, GintWkuint = 1u << 31;
        private const uint EpEna = 1u << 31, EpDis = 1u << 30, EpStall = 1u << 21;
        private const uint EpSnak = 1u << 27, EpCnak = 1u << 26;
        private const uint InXfrc = 1u << 0, InTxfe = 1u << 7;
        private const uint OutXfrc = 1u << 0, OutStup = 1u << 3;
        private const uint PktOutData = 2, PktOutDone = 3, PktSetupDone = 4, PktSetupData = 6;
        private const int Eps = 4, Ep0Max = 64, BulkMax = 64;
        private const int DataInEp = 1, DataOutEp = 1;

        private readonly object sync = new object();
        private readonly Dictionary<long, uint> regs = new Dictionary<long, uint>();
        private uint gintLatched;

        private readonly uint[] diepctl = new uint[Eps], diepint = new uint[Eps], dieptsiz = new uint[Eps];
        private readonly uint[] doepctl = new uint[Eps], doepint = new uint[Eps], doeptsiz = new uint[Eps];
        private readonly List<byte>[] txFifo = new List<byte>[Eps];
        private readonly bool[] inArmed = new bool[Eps];
        private readonly uint[] inSize = new uint[Eps];

        private sealed class RxEntry
        {
            public uint Status;
            public byte[] Data = new byte[0];
        }
        private readonly Queue<RxEntry> rxFifo = new Queue<RxEntry>();
        private byte[] rxData = new byte[0];
        private int rxPos;

        private readonly EmbrUsbHostServer hostServer;

        public EmbrUsbOtgFs(
            IMachine machine,
            ulong resetCauseAddress = 0x60000004,
            ulong ramBase = 0x20000000,
            uint ramSize = 0x20000)
        {
            for (int i = 0; i < Eps; i++)
            {
                txFifo[i] = new List<byte>();
            }
            hostServer = new EmbrUsbHostServer(machine, this, this, sync)
            {
                ResetCauseAddress = resetCauseAddress,
                RamBase = ramBase,
                RamSize = ramSize,
            };
        }

        public ulong ResetCauseAddress
        {
            get => hostServer.ResetCauseAddress;
            set => hostServer.ResetCauseAddress = value;
        }

        public ulong RamBase
        {
            get => hostServer.RamBase;
            set => hostServer.RamBase = value;
        }

        public uint RamSize
        {
            get => hostServer.RamSize;
            set => hostServer.RamSize = value;
        }

        public uint ResetCausePin
        {
            get => hostServer.ResetCausePin;
            set => hostServer.ResetCausePin = value;
        }

        public uint ResetCausePower
        {
            get => hostServer.ResetCausePower;
            set => hostServer.ResetCausePower = value;
        }

        public byte[] CapturedDeviceDescriptor => hostServer.CapturedDeviceDescriptor;
        public byte[] CapturedConfigDescriptor => hostServer.CapturedConfigDescriptor;
        public string CapturedManufacturerString => hostServer.CapturedManufacturerString;
        public string CapturedProductString => hostServer.CapturedProductString;
        public string CapturedSerialString => hostServer.CapturedSerialString;
        public ushort CapturedVendorId => hostServer.CapturedVendorId;
        public ushort CapturedProductId => hostServer.CapturedProductId;
        public bool DescriptorAssertionsValid => hostServer.DescriptorAssertionsValid;

        // Called from the .resc (monitor variables cannot reach a .repl).
        public void StartSockets(int dataPort, int commandPort)
        {
            hostServer.StartSockets(dataPort, commandPort);
        }

        // The ports listened on (EmbrUsbHostServer): 0 for none.
        public int DataPort => hostServer.DataPort;
        public int CommandPort => hostServer.CommandPort;

        public void Reset()
        {
            lock (sync)
            {
                regs.Clear();
                gintLatched = 0;
                Array.Clear(diepctl, 0, Eps); Array.Clear(diepint, 0, Eps); Array.Clear(dieptsiz, 0, Eps);
                Array.Clear(doepctl, 0, Eps); Array.Clear(doepint, 0, Eps); Array.Clear(doeptsiz, 0, Eps);
                for (int i = 0; i < Eps; i++)
                {
                    txFifo[i].Clear();
                    inArmed[i] = false;
                }
                rxFifo.Clear();
                rxData = new byte[0];
                rxPos = 0;
            }
            hostServer.Reset();
            lock (sync)
            {
                UpdateIrq();
            }
        }

        public void Dispose()
        {
            hostServer.Dispose();
        }

        // ==== Bus access ====

        public uint ReadDoubleWord(long offset)
        {
            lock (sync)
            {
                hostServer.StartTicking();
                if (offset >= FifoBase && offset < FifoEnd)
                {
                    return PopRxWord();
                }
                switch (offset)
                {
                    case GRSTCTL: return (Reg(GRSTCTL) & ~0x31u) | (1u << 31); // AHBIDL; resets done
                    case GINTSTS: return Gintsts();
                    case GRXSTSR: return rxFifo.Count > 0 ? rxFifo.Peek().Status : 0;
                    case GRXSTSP: return PopRxStatus();
                    case CID: return 0x00001200;
                    case SNPSID: return 0x4F54281A; // core 2.81a, as on the STM32F411
                    case DSTS: return (hostServer.Suspended ? 1u : 0u) | (hostServer.Attached ? (3u << 1) : 0u);
                    case DAINT: return Daint();
                }
                if (TryEp(offset, InEpBase, out int n, out long r))
                {
                    if (r == EpCtl) return diepctl[n];
                    if (r == EpInt) return diepint[n] | InTxfe;
                    if (r == EpTsiz) return dieptsiz[n];
                    if (r == DTXFSTS) return 0x200; // room for any packet
                    return 0;
                }
                if (TryEp(offset, OutEpBase, out n, out r))
                {
                    if (r == EpCtl) return doepctl[n];
                    if (r == EpInt) return doepint[n];
                    if (r == EpTsiz) return doeptsiz[n];
                    return 0;
                }
                return Reg(offset);
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            lock (sync)
            {
                hostServer.StartTicking();
                if (offset >= FifoBase && offset < FifoEnd)
                {
                    int ep = (int)((offset - FifoBase) / FifoStride);
                    if (ep < Eps)
                    {
                        txFifo[ep].AddRange(BitConverter.GetBytes(value));
                        TryCompleteIn(ep);
                    }
                }
                else if (offset == GINTSTS)
                {
                    gintLatched &= ~value; // write 1 to clear
                }
                else if (offset == GRSTCTL)
                {
                    if ((value & (1u << 5)) != 0) // TXFFLSH
                    {
                        uint num = (value >> 6) & 0x1F;
                        for (int i = 0; i < Eps; i++)
                        {
                            if (num == 0x10 || num == i)
                            {
                                txFifo[i].Clear();
                                inArmed[i] = false;
                            }
                        }
                    }
                    if ((value & (1u << 4)) != 0) rxFifo.Clear(); // RXFFLSH
                    regs[GRSTCTL] = value;
                }
                else if (TryEp(offset, InEpBase, out int n, out long r))
                {
                    if (r == EpCtl) WriteInCtl(n, value);
                    else if (r == EpInt) diepint[n] &= ~value;
                    else if (r == EpTsiz) dieptsiz[n] = value;
                }
                else if (TryEp(offset, OutEpBase, out n, out r))
                {
                    if (r == EpCtl) WriteOutCtl(n, value);
                    else if (r == EpInt) doepint[n] &= ~value;
                    else if (r == EpTsiz) doeptsiz[n] = value;
                }
                else
                {
                    regs[offset] = value;
                }
                UpdateIrq();
            }
        }

        // ==== IEmbrUsbHostDevice ====

        int IEmbrUsbHostDevice.Ep0MaxPacketSize => Ep0Max;
        int IEmbrUsbHostDevice.DataOutEndpoint => DataOutEp;
        int IEmbrUsbHostDevice.BulkMaxPacketSize => BulkMax;

        bool IEmbrUsbHostDevice.IsDeviceAttachedByFirmware() =>
            (Reg(GAHBCFG) & 1) != 0 && (Reg(DCTL) & 2) == 0;

        bool IEmbrUsbHostDevice.HasPendingRxForFirmware() => rxFifo.Count > 0;

        bool IEmbrUsbHostDevice.IsEp0Stalled() =>
            ((diepctl[0] | doepctl[0]) & EpStall) != 0;

        bool IEmbrUsbHostDevice.IsEp0OutArmed() => (doepctl[0] & EpEna) != 0;

        bool IEmbrUsbHostDevice.IsDataOutArmed(out uint maxBytes)
        {
            maxBytes = doeptsiz[DataOutEp] & 0x7FFFF;
            return (doepctl[DataOutEp] & EpEna) != 0;
        }

        void IEmbrUsbHostDevice.OnHostBusReset()
        {
            gintLatched |= GintUsbrst | GintEnumdne;
        }

        void IEmbrUsbHostDevice.OnHostSuspend()
        {
            gintLatched |= GintUsbsusp;
        }

        void IEmbrUsbHostDevice.OnHostWakeup()
        {
            gintLatched |= GintWkuint;
        }

        void IEmbrUsbHostDevice.OnHostSetup(byte[] setup)
        {
            diepctl[0] &= ~EpStall;
            doepctl[0] &= ~EpStall;
            PushRx(0, PktSetupData, setup);
            PushRx(0, PktSetupDone, new byte[0]);
        }

        void IEmbrUsbHostDevice.OnHostOutData(int ep, byte[] data)
        {
            DeliverOut(ep, data);
        }

        void IEmbrUsbHostDevice.OnHostOutZlp(int ep)
        {
            DeliverOut(ep, new byte[0]);
        }

        void IEmbrUsbHostDevice.TryFlushDeviceInEndpoints()
        {
            for (int ep = 0; ep < Eps; ep++)
            {
                TryCompleteIn(ep);
            }
        }

        void IEmbrUsbHostDevice.UpdateInterrupts()
        {
            UpdateIrq();
        }

        // ==== DWC2 Endpoint & FIFO internals ====

        private void WriteInCtl(int n, uint value)
        {
            uint keep = value & ~(EpSnak | EpCnak | EpDis);
            if ((value & EpDis) != 0)
            {
                keep &= ~EpEna;
                inArmed[n] = false;
            }
            bool arm = (value & EpEna) != 0 && !inArmed[n];
            diepctl[n] = keep;
            if (arm)
            {
                inArmed[n] = true;
                inSize[n] = dieptsiz[n] & 0x7FFFF;
                txFifo[n].Clear();
                TryCompleteIn(n);
            }
        }

        private void WriteOutCtl(int n, uint value)
        {
            uint keep = value & ~(EpSnak | EpCnak | EpDis);
            if ((value & EpDis) != 0) keep &= ~EpEna;
            doepctl[n] = keep;
        }

        private uint Gintsts()
        {
            uint v = gintLatched & ~GintCmod; // always device mode
            if (rxFifo.Count > 0) v |= GintRxflvl;
            uint daint = Daint() & Reg(DAINTMSK);
            if ((daint & 0xFFFF) != 0) v |= GintIepint;
            if ((daint >> 16) != 0) v |= GintOepint;
            return v;
        }

        private uint Daint()
        {
            uint v = 0;
            for (int n = 0; n < Eps; n++)
            {
                uint emp = ((Reg(DIEPEMPMSK) >> n) & 1) << 7;
                if (((diepint[n] | InTxfe) & (Reg(DIEPMSK) | emp)) != 0) v |= 1u << n;
                if ((doepint[n] & Reg(DOEPMSK)) != 0) v |= 1u << (16 + n);
            }
            return v;
        }

        private void UpdateIrq()
        {
            bool on = (Reg(GAHBCFG) & 1) != 0 && (Gintsts() & Reg(GINTMSK)) != 0;
            IRQ.Set(on);
        }

        private void PushRx(int ep, uint pktsts, byte[] data)
        {
            rxFifo.Enqueue(new RxEntry
            {
                Status = (uint)ep | ((uint)data.Length << 4) | (pktsts << 17),
                Data = data,
            });
        }

        private uint PopRxStatus()
        {
            if (rxFifo.Count == 0) return 0;
            RxEntry e = rxFifo.Dequeue();
            rxData = e.Data;
            rxPos = 0;
            int ep = (int)(e.Status & 0xF);
            uint pktsts = (e.Status >> 17) & 0xF;
            if (pktsts == PktSetupDone)
            {
                doepint[ep] |= OutStup;
            }
            else if (pktsts == PktOutDone)
            {
                doepint[ep] |= OutXfrc;
                doepctl[ep] &= ~EpEna;
            }
            return e.Status;
        }

        private uint PopRxWord()
        {
            uint w = 0;
            for (int i = 0; i < 4; i++)
            {
                if (rxPos < rxData.Length) w |= (uint)rxData[rxPos] << (8 * i);
                rxPos++;
            }
            return w;
        }

        private void DeliverOut(int ep, byte[] data)
        {
            uint size = doeptsiz[ep] & 0x7FFFF;
            uint pkts = (doeptsiz[ep] >> 19) & 0x3FF;
            size = (uint)Math.Max(0, (int)size - data.Length);
            if (pkts > 0) pkts--;
            doeptsiz[ep] = (doeptsiz[ep] & ~0x1FFFFFFFu) | size | (pkts << 19);
            PushRx(ep, PktOutData, data);
            PushRx(ep, PktOutDone, new byte[0]);
        }

        private void TryCompleteIn(int n)
        {
            if (!inArmed[n] || hostServer.Suspended || !hostServer.Attached || txFifo[n].Count < inSize[n])
            {
                return;
            }
            byte[] data = txFifo[n].GetRange(0, (int)inSize[n]).ToArray();
            txFifo[n].Clear();
            inArmed[n] = false;
            diepctl[n] &= ~EpEna;
            dieptsiz[n] = 0;
            diepint[n] |= InXfrc;
            if (n == 0) hostServer.NotifyEp0In(data);
            else if (n == DataInEp) hostServer.SendToHost(data);
            UpdateIrq();
        }

        private uint Reg(long offset) => regs.TryGetValue(offset, out uint v) ? v : 0u;

        private static bool TryEp(long offset, long baseOffset, out int n, out long reg)
        {
            n = 0;
            reg = 0;
            if (offset < baseOffset || offset >= baseOffset + Eps * EpStride) return false;
            n = (int)((offset - baseOffset) / EpStride);
            reg = (offset - baseOffset) % EpStride;
            return true;
        }
    }
}
