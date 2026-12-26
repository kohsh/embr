//
// EmbrEspTwai.cs - ESP32-P4 and ESP32-S3 TWAI (SJA1000 classic CAN) twin.
//
// Reference: ESP32-S3 TRM §29 (TWAI), ESP32-P4 TRM (TWAI).
// Connects to Renode's built-in CANHub via ICAN. Refuses what the manual
// forbids: writing timing/filter/EWL/mode bits outside Reset Mode (RM=1), and
// issuing TX commands while RM=1 or in Listen-Only Mode (LOM=1). Models the
// SJA1000 single acceptance filter, self-reception loopback (STM + SRR),
// 32-frame RX FIFO, TEC/REC, EWL, Error Passive, Bus Off (auto-entering RM=1),
// and Bus-Off recovery when firmware clears RM=0.
//

using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Core.CAN;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.CAN
{
    public class EmbrEspTwai : IDoubleWordPeripheral, IKnownSize, ICAN
    {
        public EmbrEspTwai(IMachine machine)
        {
            this.machine = machine;
            IRQ = new GPIO();
            Reset();
        }

        public GPIO IRQ { get; }
        public long Size => 0x1000;

        public event Action<CANMessageFrame> FrameSent;

        public bool IsBusOff => busOff;

        public void SetBusError(bool active)
        {
            busErrorForced = active;
            if(!active && busOff && recovering)
            {
                CompleteRecovery();
            }
        }

        public void Reset()
        {
            mode = ModeRm;
            intrStatus = 0U;
            intrEnable = 0U;
            btr0 = 0U;
            btr1 = 0U;
            ewl = 96U;
            tec = 0;
            rec = 0;
            clockDiv = 0x80U;
            dos = false;
            tcs = true;
            errStatus = false;
            errPassive = false;
            busOff = false;
            recovering = false;
            busErrorForced = false;
            for(var i = 0; i < 4; i++)
            {
                acr[i] = 0;
                amr[i] = 0xFF;
            }
            for(var i = 0; i < 13; i++)
            {
                txBuf[i] = 0;
            }
            rxFifo.Clear();
            UpdateIrq();
        }

        public uint ReadDoubleWord(long offset)
        {
            switch(offset)
            {
            case RegMode: return mode;
            case RegStatus: return BuildStatus();
            case RegIntr:
            {
                var val = intrStatus | (rxFifo.Count > 0 ? IntrRi : 0U);
                // SJA1000: reading INTERRUPT_REG clears all bits except RI (which reflects RX FIFO).
                intrStatus = 0U;
                UpdateIrq();
                return val;
            }
            case RegIntrEna: return intrEnable;
            case RegBtr0: return btr0;
            case RegBtr1: return btr1;
            case RegAlc: return 0U;
            case RegEcc: return 0U;
            case RegEwl: return ewl;
            case RegRec: return (uint)(rec & 0xFF);
            case RegTec: return (uint)(tec & 0xFF);
            case RegRxCnt: return (uint)rxFifo.Count;
            case RegClkDiv: return clockDiv;
            default:
                if(offset >= RegData0 && offset <= RegData12 && ((offset - RegData0) % 4) == 0)
                {
                    var idx = (int)((offset - RegData0) / 4);
                    if((mode & ModeRm) != 0)
                    {
                        if(idx < 4) return acr[idx];
                        if(idx < 8) return amr[idx - 4];
                        return 0U;
                    }
                    if(rxFifo.Count > 0)
                    {
                        return rxFifo.Peek()[idx];
                    }
                    return 0U;
                }
                return 0U;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            switch(offset)
            {
            case RegMode:
                HandleModeWrite(value);
                break;
            case RegCmd:
                HandleCmdWrite(value);
                break;
            case RegIntrEna:
                intrEnable = value & 0x1FFU;
                UpdateIrq();
                break;
            case RegBtr0:
                if((mode & ModeRm) == 0)
                {
                    this.Log(LogLevel.Error, "TWAI_BUS_TIMING_0 written outside Reset Mode (RM=0)");
                    return;
                }
                btr0 = value;
                break;
            case RegBtr1:
                if((mode & ModeRm) == 0)
                {
                    this.Log(LogLevel.Error, "TWAI_BUS_TIMING_1 written outside Reset Mode (RM=0)");
                    return;
                }
                btr1 = value;
                break;
            case RegEwl:
                if((mode & ModeRm) == 0)
                {
                    this.Log(LogLevel.Error, "TWAI_ERR_WARNING_LIMIT written outside Reset Mode (RM=0)");
                    return;
                }
                ewl = value & 0xFFU;
                break;
            case RegRec:
                if((mode & ModeRm) == 0)
                {
                    this.Log(LogLevel.Error, "TWAI_RX_ERR_CNT written outside Reset Mode (RM=0)");
                    return;
                }
                rec = (int)(value & 0xFFU);
                break;
            case RegTec:
                if((mode & ModeRm) == 0)
                {
                    this.Log(LogLevel.Error, "TWAI_TX_ERR_CNT written outside Reset Mode (RM=0)");
                    return;
                }
                tec = (int)(value & 0xFFU);
                break;
            case RegClkDiv:
                clockDiv = value;
                break;
            default:
                if(offset >= RegData0 && offset <= RegData12 && ((offset - RegData0) % 4) == 0)
                {
                    var idx = (int)((offset - RegData0) / 4);
                    if((mode & ModeRm) != 0)
                    {
                        if(idx < 4) acr[idx] = (byte)(value & 0xFFU);
                        else if(idx < 8) amr[idx - 4] = (byte)(value & 0xFFU);
                    }
                    else
                    {
                        txBuf[idx] = (byte)(value & 0xFFU);
                    }
                }
                break;
            }
        }

        public void OnFrameReceived(CANMessageFrame message)
        {
            if((mode & ModeRm) != 0 || busOff || message.FDFormat)
            {
                return;
            }
            if((mode & ModeStm) != 0)
            {
                // Self-test loopback isolates from external bus frames.
                return;
            }
            DeliverRxFrame(message);
        }

        private void HandleModeWrite(uint value)
        {
            var wasRm = (mode & ModeRm) != 0;
            var wantRm = (value & ModeRm) != 0;
            if(!wasRm && !wantRm)
            {
                // LOM / STM / AFM may only be modified in Reset Mode.
                if((value & (ModeLom | ModeStm | ModeAfm)) != (mode & (ModeLom | ModeStm | ModeAfm)))
                {
                    this.Log(LogLevel.Error, "TWAI mode bits changed outside Reset Mode (RM=0)");
                }
                return;
            }
            mode = value & 0xFU;
            if(wasRm && !wantRm && busOff)
            {
                // Exiting Reset Mode while BS=1 initiates 128 x 11 bit bus recovery.
                recovering = true;
                if(!busErrorForced)
                {
                    CompleteRecovery();
                }
            }
        }

        private void CompleteRecovery()
        {
            busOff = false;
            recovering = false;
            errStatus = false;
            errPassive = false;
            tec = 0;
            rec = 0;
            intrStatus |= IntrEi;
            this.Log(LogLevel.Info, "twai: bus-off recovered");
            UpdateIrq();
        }

        private void HandleCmdWrite(uint value)
        {
            if((value & CmdRrb) != 0 && rxFifo.Count > 0)
            {
                rxFifo.Dequeue();
            }
            if((value & CmdCdo) != 0)
            {
                dos = false;
            }
            var wantTx = (value & CmdTr) != 0;
            var wantSrr = (value & CmdSrr) != 0;
            if(wantTx || wantSrr)
            {
                if((mode & ModeRm) != 0 || busOff)
                {
                    this.Log(LogLevel.Error, "TWAI TX requested while in Reset Mode or Bus Off");
                    return;
                }
                if((mode & ModeLom) != 0)
                {
                    this.Log(LogLevel.Error, "TWAI TX requested in Listen-Only Mode");
                    return;
                }
                var frame = ParseTxBuffer();
                if(wantSrr && (mode & ModeStm) != 0)
                {
                    tcs = true;
                    intrStatus |= IntrTi;
                    DeliverRxFrame(frame);
                }
                else if(busErrorForced)
                {
                    tcs = false;
                    RecordTxBusError();
                    intrStatus |= IntrTi;
                }
                else
                {
                    tcs = true;
                    if(tec > 0)
                    {
                        tec--;
                        UpdateErrorCounters();
                    }
                    intrStatus |= IntrTi;
                    FrameSent?.Invoke(frame);
                }
            }
            UpdateIrq();
        }

        private void RecordTxBusError()
        {
            tec += 8;
            if(tec >= 256)
            {
                // SJA1000 / ESP32 TRM: entering bus-off sets RM=1, BS=1, ES=1, TEC=128, REC=0.
                busOff = true;
                errStatus = true;
                errPassive = true;
                tec = 128;
                rec = 0;
                mode |= ModeRm;
                intrStatus |= IntrEi | IntrEpi;
                this.Log(LogLevel.Info, "twai: entered bus-off");
                UpdateIrq();
                return;
            }
            UpdateErrorCounters();
        }

        private void UpdateErrorCounters()
        {
            var newEs = tec >= (int)ewl || rec >= (int)ewl;
            var newEp = tec >= 128 || rec >= 128;
            if(newEs != errStatus)
            {
                errStatus = newEs;
                intrStatus |= IntrEi;
            }
            if(newEp != errPassive)
            {
                errPassive = newEp;
                intrStatus |= IntrEpi;
            }
            UpdateIrq();
        }

        private CANMessageFrame ParseTxBuffer()
        {
            var info = txBuf[0];
            var dlc = info & 0x0F;
            var rtr = (info & 0x40) != 0;
            var ext = (info & 0x80) != 0;
            uint id;
            int dataOff;
            if(ext)
            {
                id = (((uint)txBuf[1] << 24) | ((uint)txBuf[2] << 16) | ((uint)txBuf[3] << 8) | txBuf[4]) >> 3;
                dataOff = 5;
            }
            else
            {
                id = (((uint)txBuf[1] << 8) | txBuf[2]) >> 5;
                dataOff = 3;
            }
            var len = rtr ? 0 : Math.Min(dlc, 8);
            var data = new byte[len];
            for(var i = 0; i < len; i++)
            {
                data[i] = txBuf[dataOff + i];
            }
            return ext
                ? CANMessageFrame.CreateWithExtendedId(id, data, true, rtr, false, false)
                : new CANMessageFrame(id, data, false, rtr, false, false);
        }

        private void DeliverRxFrame(CANMessageFrame msg)
        {
            if(!PassesSingleFilter(msg))
            {
                return;
            }
            if(rxFifo.Count >= MaxRxFifoFrames)
            {
                dos = true;
                UpdateIrq();
                return;
            }
            var buf = new byte[13];
            var data = msg.Data ?? Array.Empty<byte>();
            var len = msg.RemoteFrame ? 0 : Math.Min(data.Length, 8);
            buf[0] = (byte)((len & 0x0F) | (msg.RemoteFrame ? 0x40 : 0) | (msg.ExtendedFormat ? 0x80 : 0));
            if(msg.ExtendedFormat)
            {
                var shifted = (msg.ExtendedId & 0x1FFFFFFFU) << 3;
                buf[1] = (byte)((shifted >> 24) & 0xFF);
                buf[2] = (byte)((shifted >> 16) & 0xFF);
                buf[3] = (byte)((shifted >> 8) & 0xFF);
                buf[4] = (byte)(shifted & 0xFF);
                for(var i = 0; i < len; i++)
                {
                    buf[5 + i] = data[i];
                }
            }
            else
            {
                var shifted = (msg.StandardIdPart & 0x7FFU) << 5;
                buf[1] = (byte)((shifted >> 8) & 0xFF);
                buf[2] = (byte)(shifted & 0xFF);
                for(var i = 0; i < len; i++)
                {
                    buf[3 + i] = data[i];
                }
            }
            rxFifo.Enqueue(buf);
            UpdateIrq();
        }

        private bool PassesSingleFilter(CANMessageFrame msg)
        {
            // SJA1000 single filter (AFM=1): bit=1 in AMR means don't care.
            if(msg.ExtendedFormat)
            {
                var shifted = (msg.ExtendedId & 0x1FFFFFFFU) << 3;
                byte[] b =
                {
                    (byte)((shifted >> 24) & 0xFF),
                    (byte)((shifted >> 16) & 0xFF),
                    (byte)((shifted >> 8) & 0xFF),
                    (byte)(shifted & 0xFF),
                };
                for(var i = 0; i < 4; i++)
                {
                    if(((b[i] ^ acr[i]) & ~amr[i]) != 0)
                    {
                        return false;
                    }
                }
                return true;
            }
            else
            {
                var shifted = (msg.StandardIdPart & 0x7FFU) << 5;
                var b0 = (byte)((shifted >> 8) & 0xFF);
                var b1 = (byte)(shifted & 0xE0);
                if(((b0 ^ acr[0]) & ~amr[0]) != 0)
                {
                    return false;
                }
                if(((b1 ^ acr[1]) & ~(amr[1] | 0x1F)) != 0)
                {
                    return false;
                }
                return true;
            }
        }

        private uint BuildStatus()
        {
            return (rxFifo.Count > 0 ? StatusRbs : 0U)
                 | (dos ? StatusDos : 0U)
                 | StatusTbs
                 | (tcs ? StatusTcs : 0U)
                 | (errStatus ? StatusEs : 0U)
                 | (busOff ? StatusBs : 0U);
        }

        private void UpdateIrq()
        {
            var effective = intrStatus | (rxFifo.Count > 0 ? IntrRi : 0U);
            IRQ.Set((effective & intrEnable) != 0U);
        }

        private const long RegMode = 0x00, RegCmd = 0x04, RegStatus = 0x08;
        private const long RegIntr = 0x0C, RegIntrEna = 0x10;
        private const long RegBtr0 = 0x18, RegBtr1 = 0x1C;
        private const long RegAlc = 0x2C, RegEcc = 0x30, RegEwl = 0x34;
        private const long RegRec = 0x38, RegTec = 0x3C;
        private const long RegData0 = 0x40, RegData12 = 0x70;
        private const long RegRxCnt = 0x74, RegClkDiv = 0x7C;

        private const uint ModeRm = 1U << 0, ModeLom = 1U << 1, ModeStm = 1U << 2, ModeAfm = 1U << 3;
        private const uint CmdTr = 1U << 0, CmdRrb = 1U << 2, CmdCdo = 1U << 3, CmdSrr = 1U << 4;
        private const uint StatusRbs = 1U << 0, StatusDos = 1U << 1, StatusTbs = 1U << 2;
        private const uint StatusTcs = 1U << 3, StatusEs = 1U << 6, StatusBs = 1U << 7;
        private const uint IntrRi = 1U << 0, IntrTi = 1U << 1, IntrEi = 1U << 2, IntrEpi = 1U << 5;
        private const int MaxRxFifoFrames = 32;

        private readonly IMachine machine;
        private readonly byte[] acr = new byte[4];
        private readonly byte[] amr = new byte[4];
        private readonly byte[] txBuf = new byte[13];
        private readonly Queue<byte[]> rxFifo = new Queue<byte[]>();

        private uint mode, intrStatus, intrEnable, btr0, btr1, ewl, clockDiv;
        private int tec, rec;
        private bool dos, tcs, errStatus, errPassive, busOff, recovering, busErrorForced;
    }
}
