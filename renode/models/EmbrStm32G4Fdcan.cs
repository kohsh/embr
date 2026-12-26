//
// EmbrStm32G4Fdcan.cs - STM32G474 FDCAN twin (RM0440 §44).
//
// Models STM32G4's fixed 0x350-byte per-instance Message RAM (Table 399):
//   +0x000: 28 std filters (4 B)     +0x070: 8 ext filters (8 B)
//   +0x0B0: 3 RX FIFO 0 (72 B)       +0x188: 3 RX FIFO 1 (72 B)
//   +0x260: 3 TX Event FIFO (8 B)    +0x278: 3 TX buffers (72 B)
//
// Connects to Renode's built-in CANHub via ICAN. Refuses what RM0440 forbids:
// protected configuration writes while INIT=0 or CCE=0, TXBAR writes while
// INIT=1 or in listen-only mode, and FD/BRS frames when FDOE/BRSE are off.
// Models TEC/REC, Error Warning (>=96), Error Passive (>=128), Bus Off (>=256,
// sets CCCR.INIT=1), and recovery on clearing CCCR.INIT.
//

using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Core.CAN;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Memory;

namespace Antmicro.Renode.Peripherals.CAN
{
    public class EmbrStm32G4Fdcan : IDoubleWordPeripheral, IKnownSize, ICAN
    {
        public EmbrStm32G4Fdcan(IMachine machine, ArrayMemory messageRam, uint ramOffset = 0)
        {
            this.machine = machine;
            this.messageRam = messageRam;
            this.ramOffset = ramOffset;
            Int0 = new GPIO();
            Int1 = new GPIO();
            Reset();
        }

        public GPIO Int0 { get; }
        public GPIO Int1 { get; }
        public long Size => 0x400;

        public event Action<CANMessageFrame> FrameSent;

        public bool IsBusOff => busOff;

        public void SetBusError(bool active)
        {
            busErrorForced = active;
            if(!active && busOff && (cccr & CccrInit) == 0)
            {
                // Recovery was already initiated while bus was held; complete now.
                busOff = false;
                errPassive = false;
                errWarn = false;
                tec = 0;
                rec = 0;
                ir |= IrBo | IrEp | IrEw;
                this.Log(LogLevel.Info, "fdcan: bus-off recovered");
                UpdateIrqs();
            }
        }

        public void Reset()
        {
            cccr = CccrInit;
            dbtp = 0x00000A33U;
            test = 0U;
            nbtp = 0x06000A03U;
            rxgfc = 0U;
            txbc = 0U;
            ir = 0U;
            ie = 0U;
            ils = 0U;
            ile = 0U;
            ckdiv = 0U;
            tec = 0;
            rec = 0;
            errWarn = false;
            errPassive = false;
            busOff = false;
            busErrorForced = false;
            f0Get = 0;
            f0Put = 0;
            f0Fill = 0;
            f0Lost = false;
            txPut = 0;
            UpdateIrqs();
        }

        public uint ReadDoubleWord(long offset)
        {
            switch(offset)
            {
            case RegCrel: return 0x32141218U;
            case RegEndn: return 0x87654321U;
            case RegDbtp: return dbtp;
            case RegTest: return test;
            case RegCccr: return cccr;
            case RegNbtp: return nbtp;
            case RegEcr:
                return ((uint)(tec & 0xFF)) | (((uint)(rec & 0x7F)) << 8) | (errPassive ? (1U << 15) : 0U);
            case RegPsr:
                return (errPassive ? PsrEp : 0U) | (errWarn ? PsrEw : 0U) | (busOff ? PsrBo : 0U);
            case RegIr: return ir;
            case RegIe: return ie;
            case RegIls: return ils;
            case RegIle: return ile;
            case RegRxgfc: return rxgfc;
            case RegRxf0s:
                return (uint)(f0Fill & 0xFU)
                     | ((uint)(f0Get & 0x3U) << 8)
                     | ((uint)(f0Put & 0x3U) << 16)
                     | (f0Fill >= RxFifoSize ? (1U << 24) : 0U)
                     | (f0Lost ? (1U << 25) : 0U);
            case RegTxbc: return txbc;
            case RegTxfqs:
                return 3U | ((uint)(txPut & 0x3U) << 16);
            case RegTxbrp: return 0U;
            case RegCkdiv: return ckdiv;
            default: return 0U;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            switch(offset)
            {
            case RegCccr:
                HandleCccrWrite(value);
                break;
            case RegDbtp:
                if(!ConfigWritable())
                {
                    this.Log(LogLevel.Error, "FDCAN_DBTP written without INIT=1 and CCE=1 (RM0440 §44.4.3)");
                    return;
                }
                dbtp = value;
                break;
            case RegNbtp:
                if(!ConfigWritable())
                {
                    this.Log(LogLevel.Error, "FDCAN_NBTP written without INIT=1 and CCE=1 (RM0440 §44.4.4)");
                    return;
                }
                nbtp = value;
                break;
            case RegTest:
                if((cccr & CccrTest) == 0)
                {
                    this.Log(LogLevel.Error, "FDCAN_TEST written without CCCR.TEST=1 (RM0440 §44.4.2)");
                    return;
                }
                test = value;
                break;
            case RegRxgfc:
                if(!ConfigWritable())
                {
                    this.Log(LogLevel.Error, "FDCAN_RXGFC written without INIT=1 and CCE=1 (RM0440 §44.4.18)");
                    return;
                }
                rxgfc = value;
                break;
            case RegTxbc:
                if(!ConfigWritable())
                {
                    this.Log(LogLevel.Error, "FDCAN_TXBC written without INIT=1 and CCE=1 (RM0440 §44.4.24)");
                    return;
                }
                txbc = value;
                break;
            case RegIr:
                ir &= ~value;
                UpdateIrqs();
                break;
            case RegIe:
                ie = value;
                UpdateIrqs();
                break;
            case RegIls:
                ils = value;
                UpdateIrqs();
                break;
            case RegIle:
                ile = value & 0x3U;
                UpdateIrqs();
                break;
            case RegRxf0a:
                AckRxFifo0(value & 0x3U);
                break;
            case RegTxbar:
                HandleTxBar(value & 0x7U);
                break;
            case RegCkdiv:
                if(!ConfigWritable())
                {
                    this.Log(LogLevel.Error, "FDCAN_CKDIV written without INIT=1 and CCE=1 (RM0440 §44.4.32)");
                    return;
                }
                ckdiv = value & 0xFU;
                break;
            }
        }

        public void OnFrameReceived(CANMessageFrame message)
        {
            if((cccr & CccrInit) != 0 || busOff)
            {
                return;
            }
            if(IsInternalLoopback())
            {
                // Internal loopback disconnects the external bus RX.
                return;
            }
            if(message.FDFormat && (cccr & CccrFdoe) == 0)
            {
                return;
            }
            DeliverToRxFifo0(message);
        }

        private bool ConfigWritable() => (cccr & CccrInit) != 0 && (cccr & CccrCce) != 0;

        private bool IsInternalLoopback() => (cccr & CccrTest) != 0 && (test & TestLbck) != 0 && (cccr & CccrMon) != 0;

        private void HandleCccrWrite(uint value)
        {
            var wasInit = (cccr & CccrInit) != 0;
            var wantInit = (value & CccrInit) != 0;
            if(ConfigWritable())
            {
                cccr = value & ~CccrCsa;
            }
            else if(wasInit)
            {
                // Only INIT, CCE, CSR can change before CCE is set.
                cccr = (cccr & ~(CccrInit | CccrCce | CccrCsr)) | (value & (CccrInit | CccrCce | CccrCsr));
            }
            else
            {
                // Leaving operational mode: only INIT and CSR may be written.
                cccr = (cccr & ~(CccrInit | CccrCsr)) | (value & (CccrInit | CccrCsr));
            }
            if((cccr & CccrCsr) != 0)
            {
                cccr |= CccrCsa | CccrInit;
            }
            if(!wantInit)
            {
                cccr &= ~CccrCce;
                if(busOff && !busErrorForced)
                {
                    // RM0440 §44.3.1: clearing CCCR.INIT after bus-off recovers once bus is recessive.
                    busOff = false;
                    errPassive = false;
                    errWarn = false;
                    tec = 0;
                    rec = 0;
                    ir |= IrBo | IrEp | IrEw;
                    this.Log(LogLevel.Info, "fdcan: bus-off recovered");
                    UpdateIrqs();
                }
            }
        }

        private void HandleTxBar(uint mask)
        {
            if(mask == 0)
            {
                return;
            }
            if((cccr & CccrInit) != 0 || busOff)
            {
                this.Log(LogLevel.Error, "FDCAN_TXBAR written while INIT=1 or Bus Off (RM0440 §44.4.27)");
                return;
            }
            if((cccr & CccrMon) != 0 && !IsInternalLoopback())
            {
                this.Log(LogLevel.Error, "FDCAN_TXBAR written in Bus Monitoring (listen-only) mode (RM0440 §44.3.1.3)");
                return;
            }
            for(var idx = 0; idx < 3; idx++)
            {
                if((mask & (1U << idx)) == 0)
                {
                    continue;
                }
                txPut = (idx + 1) % 3;
                var frame = ReadTxBuffer(idx);
                if(frame == null)
                {
                    continue;
                }
                if(IsInternalLoopback())
                {
                    DeliverToRxFifo0(frame);
                    continue;
                }
                if(busErrorForced)
                {
                    RecordTxBusError();
                    continue;
                }
                if(tec > 0)
                {
                    tec--;
                    UpdateErrorState();
                }
                FrameSent?.Invoke(frame);
            }
        }

        private CANMessageFrame ReadTxBuffer(int idx)
        {
            var baseOff = ramOffset + RamTxb + (uint)(idx * ElemBytes);
            var t0 = ReadRamWord(baseOff);
            var t1 = ReadRamWord(baseOff + 4);
            var ext = (t0 & (1U << 30)) != 0;
            var rtr = (t0 & (1U << 29)) != 0;
            var id = ext ? (t0 & 0x1FFFFFFFU) : ((t0 >> 18) & 0x7FFU);
            var fdf = (t1 & (1U << 21)) != 0;
            var brs = (t1 & (1U << 20)) != 0;
            var dlc = (int)((t1 >> 16) & 0xFU);

            if(fdf && (cccr & CccrFdoe) == 0)
            {
                this.Log(LogLevel.Error, "FDCAN FD frame queued while CCCR.FDOE=0 (RM0440 §44.3.1)");
                return null;
            }
            if(brs && (cccr & CccrBrse) == 0)
            {
                this.Log(LogLevel.Error, "FDCAN BRS frame queued while CCCR.BRSE=0 (RM0440 §44.3.1)");
                return null;
            }
            var len = DlcToLen(dlc, fdf);
            var data = new byte[rtr ? 0 : len];
            for(var i = 0; i < data.Length; i++)
            {
                var word = ReadRamWord(baseOff + 8 + (uint)((i / 4) * 4));
                data[i] = (byte)((word >> ((i % 4) * 8)) & 0xFFU);
            }
            return ext
                ? CANMessageFrame.CreateWithExtendedId(id, data, true, rtr, fdf, brs)
                : new CANMessageFrame(id, data, false, rtr, fdf, brs);
        }

        private void RecordTxBusError()
        {
            // ISO 11898-1: each failed TX increments TEC by 8 until bus-off (>=256).
            tec += 8;
            if(tec >= 256)
            {
                tec = 256;
                busOff = true;
                errPassive = true;
                errWarn = true;
                cccr |= CccrInit;
                ir |= IrBo | IrEp | IrEw;
                this.Log(LogLevel.Info, "fdcan: entered bus-off (TEC=256)");
                UpdateIrqs();
                return;
            }
            UpdateErrorState();
        }

        private void UpdateErrorState()
        {
            var newWarn = tec >= 96 || rec >= 96;
            var newPass = tec >= 128 || rec >= 128;
            if(newWarn != errWarn)
            {
                errWarn = newWarn;
                ir |= IrEw;
            }
            if(newPass != errPassive)
            {
                errPassive = newPass;
                ir |= IrEp;
            }
            UpdateIrqs();
        }

        private void DeliverToRxFifo0(CANMessageFrame msg)
        {
            if(!PassesFilter(msg))
            {
                return;
            }
            if(f0Fill >= RxFifoSize)
            {
                f0Lost = true;
                ir |= IrRf0l;
                UpdateIrqs();
                return;
            }
            var baseOff = ramOffset + RamRxf0 + (uint)(f0Put * ElemBytes);
            var id = msg.ExtendedFormat ? msg.ExtendedId : msg.StandardIdPart;
            var r0 = msg.ExtendedFormat ? ((1U << 30) | (id & 0x1FFFFFFFU)) : ((id & 0x7FFU) << 18);
            if(msg.RemoteFrame)
            {
                r0 |= 1U << 29;
            }
            var data = msg.Data ?? Array.Empty<byte>();
            var dlc = LenToDlc(data.Length, msg.FDFormat);
            var r1 = ((uint)dlc << 16)
                   | (msg.FDFormat ? (1U << 21) : 0U)
                   | (msg.BitRateSwitch ? (1U << 20) : 0U);
            WriteRamWord(baseOff, r0);
            WriteRamWord(baseOff + 4, r1);
            var nWords = (data.Length + 3) / 4;
            for(var w = 0; w < nWords; w++)
            {
                uint word = 0;
                for(var b = 0; b < 4 && (w * 4 + b) < data.Length; b++)
                {
                    word |= (uint)data[w * 4 + b] << (b * 8);
                }
                WriteRamWord(baseOff + 8 + (uint)(w * 4), word);
            }
            f0Put = (f0Put + 1) % RxFifoSize;
            f0Fill++;
            ir |= IrRf0n;
            UpdateIrqs();
        }

        private bool PassesFilter(CANMessageFrame msg)
        {
            if(!msg.ExtendedFormat)
            {
                var lss = (int)((rxgfc >> 16) & 0x1FU);
                var id = msg.StandardIdPart & 0x7FFU;
                for(var i = 0; i < lss && i < 28; i++)
                {
                    var elem = ReadRamWord(ramOffset + RamFlssa + (uint)(i * 4));
                    var sft = (elem >> 30) & 0x3U;
                    var sfec = (elem >> 27) & 0x7U;
                    var sfid1 = (elem >> 16) & 0x7FFU;
                    var sfid2 = elem & 0x7FFU;
                    if(sfec == 0)
                    {
                        continue;
                    }
                    var match = (sft == 0 && id >= sfid1 && id <= sfid2)
                             || (sft == 1 && (id == sfid1 || id == sfid2))
                             || (sft == 2 && (id & sfid2) == (sfid1 & sfid2));
                    if(match)
                    {
                        return sfec == 1;
                    }
                }
                var anfs = (rxgfc >> 4) & 0x3U;
                return anfs == 0;
            }
            else
            {
                var lse = (int)((rxgfc >> 24) & 0xFU);
                var id = msg.ExtendedId & 0x1FFFFFFFU;
                for(var i = 0; i < lse && i < 8; i++)
                {
                    var w0 = ReadRamWord(ramOffset + RamFlesa + (uint)(i * 8));
                    var w1 = ReadRamWord(ramOffset + RamFlesa + (uint)(i * 8 + 4));
                    var efec = (w0 >> 29) & 0x7U;
                    var efid1 = w0 & 0x1FFFFFFFU;
                    var eft = (w1 >> 30) & 0x3U;
                    var efid2 = w1 & 0x1FFFFFFFU;
                    if(efec == 0)
                    {
                        continue;
                    }
                    var match = (eft == 0 && id >= efid1 && id <= efid2)
                             || (eft == 1 && (id == efid1 || id == efid2))
                             || (eft == 2 && (id & efid2) == (efid1 & efid2));
                    if(match)
                    {
                        return efec == 1;
                    }
                }
                var anfe = (rxgfc >> 2) & 0x3U;
                return anfe == 0;
            }
        }

        private void AckRxFifo0(uint idx)
        {
            if(f0Fill > 0 && idx == (uint)f0Get)
            {
                f0Get = (f0Get + 1) % RxFifoSize;
                f0Fill--;
            }
            else if(f0Fill > 0)
            {
                this.Log(LogLevel.Warning, "FDCAN_RXF0A ack idx={0} != getIdx={1}", idx, f0Get);
                f0Get = (int)((idx + 1) % RxFifoSize);
                f0Fill--;
            }
        }

        private uint ReadRamWord(uint offset) => messageRam.ReadDoubleWord(offset);
        private void WriteRamWord(uint offset, uint val) => messageRam.WriteDoubleWord(offset, val);

        private void UpdateIrqs()
        {
            var active = ir & ie;
            Int0.Set((ile & 1U) != 0 && (active & ~ils) != 0);
            Int1.Set((ile & 2U) != 0 && (active & ils) != 0);
        }

        private static int DlcToLen(int dlc, bool fd)
        {
            if(dlc <= 8) return dlc;
            if(!fd) return 8;
            switch(dlc)
            {
            case 9: return 12;
            case 10: return 16;
            case 11: return 20;
            case 12: return 24;
            case 13: return 32;
            case 14: return 48;
            default: return 64;
            }
        }

        private static int LenToDlc(int len, bool fd)
        {
            if(len <= 8) return len;
            if(!fd) return 8;
            if(len <= 12) return 9;
            if(len <= 16) return 10;
            if(len <= 20) return 11;
            if(len <= 24) return 12;
            if(len <= 32) return 13;
            if(len <= 48) return 14;
            return 15;
        }

        private const long RegCrel = 0x00, RegEndn = 0x04, RegDbtp = 0x0C, RegTest = 0x10;
        private const long RegCccr = 0x18, RegNbtp = 0x1C, RegEcr = 0x40, RegPsr = 0x44;
        private const long RegIr = 0x50, RegIe = 0x54, RegIls = 0x58, RegIle = 0x5C;
        private const long RegRxgfc = 0x80, RegRxf0s = 0x90, RegRxf0a = 0x94;
        private const long RegTxbc = 0xC0, RegTxfqs = 0xC4, RegTxbrp = 0xC8, RegTxbar = 0xCC;
        private const long RegCkdiv = 0x100;

        private const uint CccrInit = 1U << 0, CccrCce = 1U << 1, CccrCsa = 1U << 3;
        private const uint CccrCsr = 1U << 4, CccrMon = 1U << 5, CccrTest = 1U << 7;
        private const uint CccrFdoe = 1U << 8, CccrBrse = 1U << 9;
        private const uint TestLbck = 1U << 4;

        private const uint PsrEp = 1U << 5, PsrEw = 1U << 6, PsrBo = 1U << 7;
        private const uint IrRf0n = 1U << 0, IrRf0l = 1U << 2;
        private const uint IrEp = 1U << 17, IrEw = 1U << 18, IrBo = 1U << 19;

        private const uint RamFlssa = 0x000, RamFlesa = 0x070, RamRxf0 = 0x0B0, RamTxb = 0x278;
        private const uint ElemBytes = 72;
        private const int RxFifoSize = 3;

        private readonly IMachine machine;
        private readonly ArrayMemory messageRam;
        private readonly uint ramOffset;

        private uint cccr, dbtp, test, nbtp, rxgfc, txbc, ir, ie, ils, ile, ckdiv;
        private int tec, rec;
        private bool errWarn, errPassive, busOff, busErrorForced;
        private int f0Get, f0Put, f0Fill;
        private bool f0Lost;
        private int txPut;
    }
}
