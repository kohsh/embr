//
// EmbrEspI2c.cs - ESP32-P4 and ESP32-S3 I2C master controller digital twin for
// Renode (ESP32-P4 TRM Ch. I2C Controller / ESP32-S3 TRM Ch. 27 I2C Controller).
//
// Models:
//  - Command RAM COMD0..COMD7 (0x58..0x74): RSTART (6), WRITE (1), READ (2),
//    STOP (3), END (4) opcodes; sets bit 31 (COMMAND_DONE) on completion.
//  - 32-byte TX and RX FIFOs accessed through DATA (0x1C), FIFO_ST (0x14),
//    FIFO_CONF (0x18: TX/RX FIFO reset bits), SR (0x08: FIFO counts & RESP_REC).
//  - CTR (0x04): MS_MODE, TRANS_START, FSM_RST, CONF_UPGATE.
//  - Interrupts INT_RAW (0x20), INT_CLR (0x24), INT_ENA (0x28), INT_STATUS (0x2C).
//  - Timing registers SCL_LOW_PERIOD (0x00), SCL_HIGH_PERIOD (0x38),
//    CLK_CONF (0x54 on S3) -> GetSclHz() and logs `i2c: scl <hz> Hz`.
//
// Manual enforcement:
//  - Refuses TRANS_START if CTR.MS_MODE == 0 or SCL_LOW_PERIOD == 0.
//  - Detects missing 7-bit address on WRITE after RSTART -> sets NACK_INT_RAW
//    and SR.RESP_REC = 1 and stops command execution.
//
using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.I2C;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class EmbrEspI2c : SimpleContainer<II2CPeripheral>, IDoubleWordPeripheral, IKnownSize
    {
        private const long RegSclLow = 0x00;
        private const long RegCtr = 0x04;
        private const long RegSr = 0x08;
        private const long RegTo = 0x0C;
        private const long RegSlaveAddr = 0x10;
        private const long RegFifoSt = 0x14;
        private const long RegFifoConf = 0x18;
        private const long RegData = 0x1C;
        private const long RegIntRaw = 0x20;
        private const long RegIntClr = 0x24;
        private const long RegIntEna = 0x28;
        private const long RegIntStatus = 0x2C;
        private const long RegSclHigh = 0x38;
        private const long RegClkConf = 0x54;
        private const long RegComd0 = 0x58;
        private const long RegComd7 = 0x74;

        private const uint CtrMsMode = 1U << 4;
        private const uint CtrTransStart = 1U << 5;
        private const uint CtrFsmRst = 1U << 10;
        private const uint CtrConfUpgate = 1U << 11;

        private const uint FifoConfRxRst = 1U << 12;
        private const uint FifoConfTxRst = 1U << 13;

        private const uint IntEndDetect = 1U << 3;
        private const uint IntByteDone = 1U << 4;
        private const uint IntTransComplete = 1U << 7;
        private const uint IntNack = 1U << 10;

        private const uint OpRstart = 6U;
        private const uint OpWrite = 1U;
        private const uint OpStop = 2U;
        private const uint OpRead = 3U;
        private const uint OpEnd = 4U;

        private readonly uint xtalHz;
        private readonly bool s3;
        private readonly uint[] regs = new uint[0x40];
        private readonly Queue<byte> txFifo = new Queue<byte>();
        private readonly Queue<byte> rxFifo = new Queue<byte>();

        private uint intRaw;
        private bool respRecNack;
        private bool expectAddrByte;
        private II2CPeripheral activeSlave;
        private readonly List<byte> slaveTxBuf = new List<byte>();
        private bool loggedScl;

        public EmbrEspI2c(IMachine machine, uint xtalHz = 40000000, bool s3 = false) : base(machine)
        {
            this.xtalHz = xtalHz;
            this.s3 = s3;
            IRQ = new GPIO();
            Reset();
        }

        public GPIO IRQ { get; }
        public long Size => 0x1000;

        public uint GetSclHz()
        {
            uint low = (regs[RegSclLow / 4] & 0x1FFU) + 1U;
            uint highReg = regs[RegSclHigh / 4];
            uint high = highReg & 0x1FFU;
            uint waitHigh = (highReg >> 9) & 0x7FU;
            uint div = 1U;
            if(s3)
            {
                div = (regs[RegClkConf / 4] & 0xFFU) + 1U;
            }
            uint period = div * (low + high + waitHigh);
            return period > 0U ? (xtalHz / period) : 0U;
        }

        public override void Reset()
        {
            Array.Clear(regs, 0, regs.Length);
            txFifo.Clear();
            rxFifo.Clear();
            slaveTxBuf.Clear();
            intRaw = 0;
            respRecNack = false;
            expectAddrByte = false;
            activeSlave = null;
            loggedScl = false;
            UpdateIrq();
        }

        public uint ReadDoubleWord(long offset)
        {
            offset &= ~3L;
            if(offset < 0 || offset >= 0x100)
            {
                return 0;
            }
            switch(offset)
            {
            case RegData:
                return rxFifo.Count > 0 ? rxFifo.Dequeue() : 0U;
            case RegSr:
                {
                    uint sr = respRecNack ? 1U : 0U;
                    sr |= ((uint)Math.Min(rxFifo.Count, 32) & 0x3FU) << 8;
                    sr |= ((uint)Math.Min(txFifo.Count, 32) & 0x3FU) << 18;
                    return sr;
                }
            case RegIntRaw:
                return intRaw;
            case RegIntStatus:
                return intRaw & regs[RegIntEna / 4];
            default:
                return regs[offset / 4];
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            offset &= ~3L;
            if(offset < 0 || offset >= 0x100)
            {
                return;
            }
            switch(offset)
            {
            case RegData:
                if(txFifo.Count < 32)
                {
                    txFifo.Enqueue((byte)(value & 0xFFU));
                }
                return;
            case RegIntClr:
                intRaw &= ~value;
                UpdateIrq();
                return;
            case RegIntEna:
                regs[RegIntEna / 4] = value;
                UpdateIrq();
                return;
            case RegIntRaw:
            case RegIntStatus:
            case RegSr:
                return;
            case RegFifoConf:
                regs[RegFifoConf / 4] = value & ~(FifoConfRxRst | FifoConfTxRst);
                if((value & FifoConfRxRst) != 0U)
                {
                    rxFifo.Clear();
                }
                if((value & FifoConfTxRst) != 0U)
                {
                    txFifo.Clear();
                }
                return;
            case RegCtr:
                regs[RegCtr / 4] = value & ~(CtrTransStart | CtrFsmRst | CtrConfUpgate);
                if((value & CtrFsmRst) != 0U)
                {
                    ResetFsm();
                }
                if((value & CtrTransStart) != 0U)
                {
                    ExecuteCommands();
                }
                return;
            case RegSclLow:
            case RegSclHigh:
            case RegClkConf:
                regs[offset / 4] = value;
                loggedScl = false;
                return;
            default:
                regs[offset / 4] = value;
                return;
            }
        }

        private void ResetFsm()
        {
            activeSlave?.FinishTransmission();
            activeSlave = null;
            slaveTxBuf.Clear();
            expectAddrByte = false;
            respRecNack = false;
        }

        private void ExecuteCommands()
        {
            if((regs[RegCtr / 4] & CtrMsMode) == 0U)
            {
                this.Log(LogLevel.Error, "ESP I2C: TRANS_START with MS_MODE=0 refused");
                return;
            }
            if((regs[RegSclLow / 4] & 0x1FFU) == 0U)
            {
                this.Log(LogLevel.Error, "ESP I2C: TRANS_START with SCL_LOW_PERIOD=0 refused");
                return;
            }
            if(!loggedScl)
            {
                loggedScl = true;
                this.Log(LogLevel.Info, "i2c: scl {0} Hz", GetSclHz());
            }

            for(int i = 0; i < 8; ++i)
            {
                uint cmd = regs[(RegComd0 / 4) + i];
                uint op = (cmd >> 11) & 0x7U;
                int byteNum = (int)(cmd & 0xFFU);
                bool ackCheckEn = (cmd & (1U << 8)) != 0U;

                switch(op)
                {
                case OpRstart:
                    FlushSlaveTx();
                    expectAddrByte = true;
                    regs[(RegComd0 / 4) + i] = cmd | (1U << 31);
                    break;

                case OpWrite:
                    for(int b = 0; b < byteNum; ++b)
                    {
                        byte data = txFifo.Count > 0 ? txFifo.Dequeue() : (byte)0;
                        if(expectAddrByte)
                        {
                            expectAddrByte = false;
                            int addr7 = data >> 1;
                            if(!TryGetByAddress(addr7, out activeSlave))
                            {
                                activeSlave = null;
                                respRecNack = true;
                                if(ackCheckEn)
                                {
                                    intRaw |= IntNack;
                                    UpdateIrq();
                                    return;
                                }
                            }
                            else
                            {
                                respRecNack = false;
                            }
                        }
                        else if(activeSlave != null)
                        {
                            slaveTxBuf.Add(data);
                        }
                        intRaw |= IntByteDone;
                    }
                    regs[(RegComd0 / 4) + i] = cmd | (1U << 31);
                    break;

                case OpRead:
                    FlushSlaveTx();
                    if(activeSlave != null && byteNum > 0)
                    {
                        var got = activeSlave.Read(byteNum);
                        for(int b = 0; b < byteNum; ++b)
                        {
                            if(rxFifo.Count < 32)
                            {
                                rxFifo.Enqueue(b < got.Length ? got[b] : (byte)0xFF);
                            }
                            intRaw |= IntByteDone;
                        }
                    }
                    regs[(RegComd0 / 4) + i] = cmd | (1U << 31);
                    break;

                case OpStop:
                    FlushSlaveTx();
                    activeSlave?.FinishTransmission();
                    activeSlave = null;
                    expectAddrByte = false;
                    regs[(RegComd0 / 4) + i] = cmd | (1U << 31);
                    intRaw |= IntTransComplete;
                    UpdateIrq();
                    return;

                case OpEnd:
                    FlushSlaveTx();
                    regs[(RegComd0 / 4) + i] = cmd | (1U << 31);
                    intRaw |= IntEndDetect;
                    UpdateIrq();
                    return;

                default:
                    this.Log(LogLevel.Error, "ESP I2C: unknown command opcode {0} in COMD{1}", op, i);
                    return;
                }
            }
            UpdateIrq();
        }

        private void FlushSlaveTx()
        {
            if(activeSlave != null && slaveTxBuf.Count > 0)
            {
                activeSlave.Write(slaveTxBuf.ToArray());
                slaveTxBuf.Clear();
            }
        }

        private void UpdateIrq()
        {
            IRQ.Set((intRaw & regs[RegIntEna / 4]) != 0U);
        }
    }
}
