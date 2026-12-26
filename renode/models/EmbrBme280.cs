//
// EmbrBme280.cs - Bosch BME280 environmental sensor I2C digital twin for Renode
// (Bosch BME280 Datasheet BST-BME280-DS002 §4.2, §5.3, §5.4, §6.2).
//
// Models:
//  - Chip ID register 0xD0 = 0x60 (read-only)
//  - Soft reset register 0xE0 (0xB6 resets registers and asserts status.im_update)
//  - Factory trimming registers 0x88..0xA1 and 0xE1..0xE7 (Table 17 defaults)
//  - ctrl_hum (0xF2) staged until ctrl_meas (0xF4) is written (§5.4.3)
//  - status (0xF3): im_update (bit 0) and measuring (bit 3) during forced mode
//  - Auto-incrementing burst reads (0xF7..0xFE and calibration blocks, §6.2.2)
//  - Settable TemperatureCentiC (0.01 deg C), PressurePa (Pa), and
//    HumidityCentiPct (0.01 %RH) mapped to raw 20-bit/16-bit ADC counts via
//    exact inversion of Bosch's §4.2.3 integer compensation formulas.
//
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.I2C;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrBme280 : II2CPeripheral
    {
        private const byte RegCalib00Start = 0x88;
        private const byte RegId = 0xD0;
        private const byte RegReset = 0xE0;
        private const byte RegCalib26Start = 0xE1;
        private const byte RegCtrlHum = 0xF2;
        private const byte RegStatus = 0xF3;
        private const byte RegCtrlMeas = 0xF4;
        private const byte RegConfig = 0xF5;
        private const byte RegDataStart = 0xF7;

        private const byte ChipId = 0x60;
        private const byte ResetMagic = 0xB6;

        // Default calibration matching Bosch BME280 Datasheet Table 17.
        private const ushort DigT1 = 27504;
        private const short DigT2 = 26435;
        private const short DigT3 = -1000;
        private const ushort DigP1 = 36477;
        private const short DigP2 = -10685;
        private const short DigP3 = 3024;
        private const short DigP4 = 2855;
        private const short DigP5 = 140;
        private const short DigP6 = -7;
        private const short DigP7 = 15500;
        private const short DigP8 = -14600;
        private const short DigP9 = 6000;
        private const byte DigH1 = 75;
        private const short DigH2 = 360;
        private const byte DigH3 = 0;
        private const short DigH4 = 320;
        private const short DigH5 = 50;
        private const sbyte DigH6 = 30;

        private readonly byte[] regs = new byte[256];
        private byte regPointer;
        private byte pendingCtrlHum;
        private byte activeCtrlHum;
        private byte ctrlMeas;
        private byte configReg;
        private readonly IMachine machine;
        private double startedUntilMs;
        private double measuredAtMs;
        private bool measuring;

        private int targetTempCentiC = 2508;
        private uint targetPressPa = 100653;
        private uint targetHumCentiPct = 4633;

        private int pendingAdcTemp = 0x80000;
        private int pendingAdcPress = 0x80000;
        private int pendingAdcHum = 0x8000;

        public EmbrBme280(IMachine machine)
        {
            this.machine = machine;
            Reset();
        }

        public int TemperatureCentiC
        {
            get => targetTempCentiC;
            set => targetTempCentiC = value;
        }

        public uint PressurePa
        {
            get => targetPressPa;
            set => targetPressPa = value;
        }

        public uint HumidityCentiPct
        {
            get => targetHumCentiPct;
            set => targetHumCentiPct = value > 10000U ? 10000U : value;
        }

        public void SetValues(int tempCentiC, uint pressPa, uint humCentiPct)
        {
            TemperatureCentiC = tempCentiC;
            PressurePa = pressPa;
            HumidityCentiPct = humCentiPct;
        }

        public void Reset()
        {
            Array.Clear(regs, 0, regs.Length);
            regPointer = 0;
            pendingCtrlHum = 0;
            activeCtrlHum = 0;
            ctrlMeas = 0;
            configReg = 0;
            startedUntilMs = 0;
            measuring = false;
            LoadCalibration();
            regs[RegId] = ChipId;
            StoreAdcRegisters(0x80000, 0x80000, 0x8000);
        }

        public void Write(byte[] data)
        {
            if(data == null || data.Length == 0)
            {
                return;
            }
            if(data.Length == 1)
            {
                // Single-byte write sets the register address for subsequent read.
                regPointer = data[0];
                return;
            }
            // BME280 Datasheet §6.2.1: writes are (register, value) pairs (no auto-increment).
            if((data.Length % 2) != 0)
            {
                this.Log(LogLevel.Error, "BME280: odd write length {0}; datasheet §6.2.1 requires (reg, val) pairs", data.Length);
            }
            for(int i = 0; i + 1 < data.Length; i += 2)
            {
                WriteRegister(data[i], data[i + 1]);
            }
        }

        public byte[] Read(int count)
        {
            var result = new byte[count];
            for(int i = 0; i < count; ++i)
            {
                result[i] = ReadRegister(regPointer);
                regPointer = (byte)((regPointer + 1) & 0xFF);
            }
            return result;
        }

        public void FinishTransmission()
        {
        }

        private void WriteRegister(byte reg, byte val)
        {
            regPointer = reg;
            switch(reg)
            {
            case RegReset:
                if(val == ResetMagic)
                {
                    pendingCtrlHum = 0;
                    activeCtrlHum = 0;
                    ctrlMeas = 0;
                    configReg = 0;
                    measuring = false;
                    startedUntilMs = NowMs + StartupMs;
                    StoreAdcRegisters(0x80000, 0x80000, 0x8000);
                }
                break;
            case RegCtrlHum:
                // Datasheet §5.4.3: staged until ctrl_meas is written.
                pendingCtrlHum = (byte)(val & 0x07);
                break;
            case RegCtrlMeas:
                activeCtrlHum = pendingCtrlHum;
                ctrlMeas = val;
                var mode = val & 0x03;
                if(mode == 1 || mode == 2)
                {
                    StartForcedMeasurement();
                }
                break;
            case RegConfig:
                configReg = val;
                break;
            case RegId:
            case RegStatus:
                this.Log(LogLevel.Warning, "BME280: write to read-only register 0x{0:X2} ignored", reg);
                break;
            default:
                break;
            }
        }

        private double NowMs => machine.ElapsedVirtualTime.TimeElapsed.TotalMilliseconds;

        // The measurement is over: the results are there, and the chip sleeps again.
        private void FinishMeasurement()
        {
            if(measuring && NowMs >= measuredAtMs)
            {
                measuring = false;
                StoreAdcRegisters(pendingAdcTemp, pendingAdcPress, pendingAdcHum);
                ctrlMeas = (byte)(ctrlMeas & ~0x03);
            }
        }

        private byte ReadRegister(byte reg)
        {
            FinishMeasurement();
            switch(reg)
            {
            case RegId:
                return ChipId;
            case RegCtrlHum:
                return pendingCtrlHum;
            case RegCtrlMeas:
                return ctrlMeas;
            case RegConfig:
                return configReg;
            case RegStatus:
                {
                    byte st = 0;
                    if(NowMs < startedUntilMs)
                    {
                        st |= 0x01;
                    }
                    if(measuring)
                    {
                        st |= 0x08;
                    }
                    return st;
                }
            default:
                return regs[reg];
            }
        }

        private void StartForcedMeasurement()
        {
            var osrsT = (ctrlMeas >> 5) & 0x07;
            var osrsP = (ctrlMeas >> 2) & 0x07;
            var osrsH = activeCtrlHum & 0x07;

            long tFine = 0;
            int adcT = osrsT != 0 ? FindAdcTemp(targetTempCentiC, out tFine) : 0x80000;
            int adcP = osrsP != 0 ? FindAdcPress(targetPressPa, tFine) : 0x80000;
            int adcH = osrsH != 0 ? FindAdcHum(targetHumCentiPct, tFine) : 0x8000;

            pendingAdcTemp = adcT;
            pendingAdcPress = adcP;
            pendingAdcHum = adcH;
            // Appendix 9.1, the longest it may take: 1.25 ms, 2.3 ms for each sample, and
            // 0.575 ms more for pressure and for humidity.
            measuredAtMs = NowMs + 1.25 + 2.3 * (Samples(osrsT) + Samples(osrsP) + Samples(osrsH))
                + (osrsP != 0 ? 0.575 : 0) + (osrsH != 0 ? 0.575 : 0);
            measuring = true;
        }

        private static int Samples(int oversampling) => oversampling == 0 ? 0 : 1 << (Math.Min(oversampling, 5) - 1);

        // Table 1: the time from reset to the first communication.
        private const double StartupMs = 2;

        private void StoreAdcRegisters(int adcT, int adcP, int adcH)
        {
            regs[0xF7] = (byte)((adcP >> 12) & 0xFF);
            regs[0xF8] = (byte)((adcP >> 4) & 0xFF);
            regs[0xF9] = (byte)((adcP & 0x0F) << 4);
            regs[0xFA] = (byte)((adcT >> 12) & 0xFF);
            regs[0xFB] = (byte)((adcT >> 4) & 0xFF);
            regs[0xFC] = (byte)((adcT & 0x0F) << 4);
            regs[0xFD] = (byte)((adcH >> 8) & 0xFF);
            regs[0xFE] = (byte)(adcH & 0xFF);
        }

        private void LoadCalibration()
        {
            PutU16Le(0x88, DigT1);
            PutS16Le(0x8A, DigT2);
            PutS16Le(0x8C, DigT3);
            PutU16Le(0x8E, DigP1);
            PutS16Le(0x90, DigP2);
            PutS16Le(0x92, DigP3);
            PutS16Le(0x94, DigP4);
            PutS16Le(0x96, DigP5);
            PutS16Le(0x98, DigP6);
            PutS16Le(0x9A, DigP7);
            PutS16Le(0x9C, DigP8);
            PutS16Le(0x9E, DigP9);
            regs[0xA1] = DigH1;
            PutS16Le(0xE1, DigH2);
            regs[0xE3] = DigH3;
            ushort u4 = (ushort)((ushort)DigH4 & 0x0FFF);
            ushort u5 = (ushort)((ushort)DigH5 & 0x0FFF);
            regs[0xE4] = (byte)(u4 >> 4);
            regs[0xE5] = (byte)((u4 & 0x0F) | ((u5 & 0x0F) << 4));
            regs[0xE6] = (byte)(u5 >> 4);
            regs[0xE7] = (byte)DigH6;
        }

        private void PutU16Le(byte reg, ushort v)
        {
            regs[reg] = (byte)(v & 0xFF);
            regs[reg + 1] = (byte)(v >> 8);
        }

        private void PutS16Le(byte reg, short v) => PutU16Le(reg, (ushort)v);

        // Exact forward compensation formulas (Datasheet §4.2.3) used by binary search.
        private static int CompensateTemp(int adcT, out long tFine)
        {
            long v1 = ((((long)adcT >> 3) - ((long)DigT1 * 2L)) * DigT2) >> 11;
            long diff = ((long)adcT >> 4) - DigT1;
            long v2 = (((diff * diff) >> 12) * DigT3) >> 14;
            tFine = v1 + v2;
            return (int)(((tFine * 5L) + 128L) >> 8);
        }

        private static uint CompensatePress(int adcP, long tFine)
        {
            long v1 = tFine - 128000L;
            long v2 = v1 * v1 * DigP6;
            v2 += (v1 * DigP5) * 131072L;
            v2 += (long)DigP4 * 34359738368L;
            v1 = ((v1 * v1 * DigP3) >> 8) + ((v1 * DigP2) * 4096L);
            v1 = ((140737488355328L + v1) * DigP1) >> 33;
            if(v1 == 0L)
            {
                return 0U;
            }
            long p = 1048576L - adcP;
            p = (((p * 2147483648L) - v2) * 3125L) / v1;
            v1 = (DigP9 * (p >> 13) * (p >> 13)) >> 25;
            v2 = (DigP8 * p) >> 19;
            p = ((p + v1 + v2) >> 8) + ((long)DigP7 * 16L);
            return p > 0L ? (uint)(p >> 8) : 0U;
        }

        private static uint CompensateHum(int adcH, long tFine)
        {
            long hxBase = tFine - 76800L;
            long termA = (((((long)adcH * 16384L) - ((long)DigH4 * 1048576L) - ((long)DigH5 * hxBase)) + 16384L) >> 15);
            long termB = ((((((hxBase * DigH6) >> 10) * (((hxBase * DigH3) >> 11) + 32768L)) >> 10) + 2097152L) * DigH2 + 8192L) >> 14;
            long hx = termA * termB;
            hx -= ((((hx >> 15) * (hx >> 15)) >> 7) * DigH1) >> 4;
            if(hx < 0L)
            {
                hx = 0L;
            }
            else if(hx > 419430400L)
            {
                hx = 419430400L;
            }
            ulong q22 = (ulong)(hx >> 12);
            uint centi = (uint)((q22 * 100UL) >> 10);
            return centi > 10000U ? 10000U : centi;
        }

        private static int FindAdcTemp(int targetCentiC, out long tFine)
        {
            int lo = 0;
            int hi = 0xFFFFF;
            while(lo < hi)
            {
                int mid = lo + ((hi - lo) / 2);
                if(CompensateTemp(mid, out _) < targetCentiC)
                {
                    lo = mid + 1;
                }
                else
                {
                    hi = mid;
                }
            }
            CompensateTemp(lo, out tFine);
            return lo;
        }

        private static int FindAdcPress(uint targetPa, long tFine)
        {
            // Pressure decreases monotonically as adc_P increases.
            int lo = 0;
            int hi = 0xFFFFF;
            while(lo < hi)
            {
                int mid = lo + ((hi - lo) / 2);
                if(CompensatePress(mid, tFine) > targetPa)
                {
                    lo = mid + 1;
                }
                else
                {
                    hi = mid;
                }
            }
            return lo;
        }

        private static int FindAdcHum(uint targetCentiPct, long tFine)
        {
            int lo = 0;
            int hi = 0xFFFF;
            while(lo < hi)
            {
                int mid = lo + ((hi - lo) / 2);
                if(CompensateHum(mid, tFine) < targetCentiPct)
                {
                    lo = mid + 1;
                }
                else
                {
                    hi = mid;
                }
            }
            return lo;
        }
    }
}
