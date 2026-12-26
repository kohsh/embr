//
// Embr STM32F411 and STM32G474 twins: the DMA controllers, for every peripheral
// (RM0383 9, RM0440 11 and 12).
//
//  - Channels ("streams" on the F4) of 8, 16 or 32 bits a side, circular or not, with
//    half-transfer and transfer-complete flags and their interrupts.
//  - What the manuals forbid is refused and logged as an error: writing a channel's
//    addresses or count while it runs, and on the F4 starting a stream with old flags.
//  - Memory-to-memory runs at once.
//
// A peripheral asks for one item at a time. On the G4 it pulses its request number at
// the DMAMUX, which knows which channel listens to it (RM0440, table 91):
//
//   adc1: ...
//       DMARequest -> dmamux@5
//
// On the F4 a stream's CHSEL selects the peripheral, so the peripheral's model calls
// ServiceChannel(). EmbrStm32Spi keeps its own time on the wire and takes the bytes
// through IEmbrStm32SpiDma, on both chips.
//
using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    // What an SPI needs, which moves bytes both ways at its own pace.
    public interface IEmbrStm32SpiDma
    {
        // Tells the SPI when a channel is turned on or off.
        void OnChange(Action changed);
        bool TryGetArmedStream(uint periphAddr, uint expectedReq, bool isTx, out int channel);
        bool ReadTxByte(int channel, out byte value);
        bool WriteRxByte(int channel, byte value);
        uint Remaining(int channel);
        bool IsEnabled(int channel);
        void CompleteStream(int channel);
    }

    public abstract class EmbrStm32DmaBase : IDoubleWordPeripheral, IKnownSize, INumberedGPIOOutput, IEmbrStm32SpiDma
    {
        protected EmbrStm32DmaBase(IMachine machine)
        {
            this.machine = machine;
            var c = new Dictionary<int, IGPIO>();
            for(var i = 0; i < Count; i++)
            {
                c[i] = new GPIO();
                Channels[i] = new Channel();
            }
            Connections = c;
        }

        public IReadOnlyDictionary<int, IGPIO> Connections { get; }
        public long Size => 0x400;

        public void OnChange(Action changed) => listeners.Add(changed);

        public virtual void Reset()
        {
            lock(Sync)
            {
                for(var i = 0; i < Count; i++)
                {
                    Channels[i] = new Channel();
                    Connections[i].Set(false);
                }
            }
        }

        public abstract uint ReadDoubleWord(long offset);
        public abstract void WriteDoubleWord(long offset, uint value);

        // Moves one item. False if the channel isn't running.
        public bool Step(int n)
        {
            lock(Sync)
            {
                var c = Channels[n];
                if(!c.Enabled || c.Left == 0)
                {
                    return false;
                }
                if(c.ToPeripheral)
                {
                    Write(c.PeripheralAt, c.PeripheralBytes, Read(c.MemoryAt, c.MemoryBytes));
                }
                else
                {
                    Write(c.MemoryAt, c.MemoryBytes, Read(c.PeripheralAt, c.PeripheralBytes));
                }
                c.PeripheralAt += c.PeripheralIncrements ? (uint)c.PeripheralBytes : 0;
                Count1(n, c);
                if(c.Left == 0)
                {
                    Finish(n, c);
                }
                UpdateIrq(n);
                return true;
            }
        }

        public bool TryGetArmedStream(uint periphAddr, uint expectedReq, bool isTx, out int channel)
        {
            lock(Sync)
            {
                for(var n = 0; n < Count; n++)
                {
                    var c = Channels[n];
                    if(!c.Enabled || c.Left == 0 || c.Peripheral != periphAddr || c.ToPeripheral != isTx)
                    {
                        continue;
                    }
                    if(RequestOf(n) != expectedReq)
                    {
                        this.Log(LogLevel.Error, "channel {0}: request {1} is not the one of 0x{2:X8}, {3}", n, RequestOf(n), periphAddr, expectedReq);
                        continue;
                    }
                    channel = n;
                    return true;
                }
            }
            channel = -1;
            return false;
        }

        public bool ReadTxByte(int n, out byte value)
        {
            lock(Sync)
            {
                value = 0xFF;
                if(!IsEnabled(n) || Channels[n].Left == 0)
                {
                    return false;
                }
                value = machine.SystemBus.ReadByte(Channels[n].MemoryAt);
                Count1(n, Channels[n]);
                return true;
            }
        }

        public bool WriteRxByte(int n, byte value)
        {
            lock(Sync)
            {
                if(!IsEnabled(n) || Channels[n].Left == 0)
                {
                    return false;
                }
                machine.SystemBus.WriteByte(Channels[n].MemoryAt, value);
                Count1(n, Channels[n]);
                return true;
            }
        }

        public uint Remaining(int n) => n >= 0 && n < Count ? Channels[n].Left : 0;

        public bool IsEnabled(int n) => n >= 0 && n < Count && Channels[n].Enabled;

        // The last byte has left the wire.
        public void CompleteStream(int n)
        {
            lock(Sync)
            {
                if(n >= 0 && n < Count)
                {
                    Finish(n, Channels[n]);
                    UpdateIrq(n);
                }
            }
        }

        // Which peripheral's requests the channel listens to.
        protected abstract uint RequestOf(int n);

        protected void Start(int n)
        {
            var c = Channels[n];
            c.Enabled = true;
            c.Total = c.Left;
            c.PeripheralAt = c.Peripheral;
            c.MemoryAt = c.Memory;
            if(c.MemoryToMemory)
            {
                while(c.Enabled && Step(n))
                {
                }
            }
            Notify();
        }

        protected void Stop(int n)
        {
            Channels[n].Enabled = false;
            Notify();
        }

        // A register that must not change while the channel runs.
        protected bool Refused(int n, string register)
        {
            if(!Channels[n].Enabled)
            {
                return false;
            }
            this.Log(LogLevel.Error, "channel {0}: write to {1} while it is enabled ignored", n, register);
            return true;
        }

        protected void UpdateIrq(int n)
        {
            var c = Channels[n];
            Connections[n].Set((c.Full && c.FullInterrupt) || (c.Half && c.HalfInterrupt));
        }

        private void Count1(int n, Channel c)
        {
            c.MemoryAt += c.MemoryIncrements ? (uint)c.MemoryBytes : 0;
            c.Left--;
            if(c.Total > 1 && c.Left == c.Total - c.Total / 2)
            {
                c.Half = true;
                UpdateIrq(n);
            }
        }

        private void Finish(int n, Channel c)
        {
            c.Full = true;
            if(c.Circular)
            {
                c.Left = c.Total;
                c.PeripheralAt = c.Peripheral;
                c.MemoryAt = c.Memory;
                return;
            }
            c.Enabled = false;
        }

        private void Notify()
        {
            foreach(var changed in listeners)
            {
                changed();
            }
        }

        private uint Read(uint address, int bytes) => bytes == 1 ? machine.SystemBus.ReadByte(address)
            : bytes == 2 ? machine.SystemBus.ReadWord(address) : machine.SystemBus.ReadDoubleWord(address);

        private void Write(uint address, int bytes, uint value)
        {
            if(bytes == 1)
            {
                machine.SystemBus.WriteByte(address, (byte)value);
            }
            else if(bytes == 2)
            {
                machine.SystemBus.WriteWord(address, (ushort)value);
            }
            else
            {
                machine.SystemBus.WriteDoubleWord(address, value);
            }
        }

        protected class Channel
        {
            public uint Config, Peripheral, Memory, Left, Total;
            public uint PeripheralAt, MemoryAt;
            public bool Enabled, ToPeripheral, MemoryToMemory, Circular, PeripheralIncrements, MemoryIncrements;
            public int PeripheralBytes = 1, MemoryBytes = 1;
            public bool Half, Full, HalfInterrupt, FullInterrupt;
        }

        protected const int Count = 8;
        protected readonly Channel[] Channels = new Channel[Count];
        protected readonly object Sync = new object();

        private readonly IMachine machine;
        private readonly List<Action> listeners = new List<Action>();
    }

    public class EmbrStm32F4Dma : EmbrStm32DmaBase
    {
        public EmbrStm32F4Dma(IMachine machine) : base(machine)
        {
        }

        public override uint ReadDoubleWord(long offset)
        {
            lock(Sync)
            {
                if(offset == Lisr || offset == Hisr)
                {
                    var first = offset == Lisr ? 0 : 4;
                    var flags = 0U;
                    for(var i = 0; i < 4; i++)
                    {
                        flags |= (Channels[first + i].Half ? HalfFlag : 0) << FlagShifts[i];
                        flags |= (Channels[first + i].Full ? FullFlag : 0) << FlagShifts[i];
                    }
                    return flags;
                }
                if(!Find(offset, out var n, out var reg))
                {
                    return 0;
                }
                var c = Channels[n];
                switch(reg)
                {
                case 0x00: return c.Config | (c.Enabled ? 1U : 0);
                case 0x04: return c.Left;
                case 0x08: return c.Peripheral;
                case 0x0C: return c.Memory;
                case 0x14: return fifo[n];
                default: return 0;
                }
            }
        }

        public override void WriteDoubleWord(long offset, uint value)
        {
            lock(Sync)
            {
                if(offset == Lifcr || offset == Hifcr)
                {
                    var first = offset == Lifcr ? 0 : 4;
                    for(var i = 0; i < 4; i++)
                    {
                        var clear = value >> FlagShifts[i];
                        Channels[first + i].Half &= (clear & HalfFlag) == 0;
                        Channels[first + i].Full &= (clear & FullFlag) == 0;
                        UpdateIrq(first + i);
                    }
                    return;
                }
                if(!Find(offset, out var n, out var reg))
                {
                    return;
                }
                var c = Channels[n];
                switch(reg)
                {
                case 0x00:
                    Configure(n, c, value);
                    return;
                case 0x04:
                    if(!Refused(n, "NDTR"))
                    {
                        c.Left = value & 0xFFFF;
                    }
                    return;
                case 0x08:
                    if(!Refused(n, "PAR"))
                    {
                        c.Peripheral = value;
                    }
                    return;
                case 0x0C:
                    if(!Refused(n, "M0AR"))
                    {
                        c.Memory = value;
                    }
                    return;
                case 0x14:
                    fifo[n] = value;
                    return;
                }
            }
        }

        // One item for the stream that listens to a peripheral: RM0383, tables 27 and 28.
        // `direction` is the stream's DIR, 0 from the peripheral and 1 to it.
        public bool ServiceChannel(int channel, int direction, int stream = -1)
        {
            var n = Listening(channel, direction, stream);
            return n >= 0 && Step(n);
        }

        public bool IsChannelActive(int channel, int direction, int stream = -1) => Listening(channel, direction, stream) >= 0;

        protected override uint RequestOf(int n) => (Channels[n].Config >> 25) & 7;

        private int Listening(int channel, int direction, int stream)
        {
            lock(Sync)
            {
                for(var n = stream < 0 ? 0 : stream; n < (stream < 0 ? Count : stream + 1); n++)
                {
                    if(Channels[n].Enabled && RequestOf(n) == (uint)channel && Channels[n].ToPeripheral == (direction == 1))
                    {
                        return n;
                    }
                }
                return -1;
            }
        }

        private void Configure(int n, Channel c, uint value)
        {
            var enable = (value & 1) != 0;
            if(c.Enabled && enable && ((value ^ c.Config) & ~InterruptEnables & ~1U) != 0)
            {
                this.Log(LogLevel.Error, "stream {0}: configuration changed while it is enabled", n);
            }
            c.Config = value & ~1U;
            c.FullInterrupt = (value & (1U << 4)) != 0;
            c.HalfInterrupt = (value & (1U << 3)) != 0;
            c.ToPeripheral = ((value >> 6) & 3) == 1;
            c.MemoryToMemory = ((value >> 6) & 3) == 2;
            c.Circular = (value & (1U << 8)) != 0;
            c.PeripheralIncrements = (value & (1U << 9)) != 0;
            c.MemoryIncrements = (value & (1U << 10)) != 0;
            c.PeripheralBytes = 1 << (int)((value >> 11) & 3);
            c.MemoryBytes = 1 << (int)((value >> 13) & 3);
            if(enable && !c.Enabled)
            {
                if(c.Half || c.Full)
                {
                    this.Log(LogLevel.Error, "stream {0}: not started, its flags are not cleared (RM0383 9.3.17)", n);
                    return;
                }
                if(c.Left == 0)
                {
                    this.Log(LogLevel.Error, "stream {0}: not started, there is nothing to move", n);
                    return;
                }
                Start(n);
            }
            else if(!enable && c.Enabled)
            {
                c.Full = true;   // Stopping a stream also sets TCIF (RM0383 9.3.17)
                Stop(n);
            }
            UpdateIrq(n);
        }

        private static bool Find(long offset, out int n, out long reg)
        {
            n = (int)((offset - FirstStream) / StreamSize);
            reg = (offset - FirstStream) % StreamSize;
            return offset >= FirstStream && n < Count;
        }

        private const long Lisr = 0x00, Hisr = 0x04, Lifcr = 0x08, Hifcr = 0x0C, FirstStream = 0x10, StreamSize = 0x18;
        private const uint HalfFlag = 1U << 4, FullFlag = 1U << 5, InterruptEnables = 0x1E;
        private static readonly int[] FlagShifts = { 0, 6, 16, 22 };

        private readonly uint[] fifo = new uint[Count];
    }

    // Input n is request n; the channel whose DMAREQ_ID says n serves it.
    public class EmbrStm32Dmamux : IDoubleWordPeripheral, IGPIOReceiver, IKnownSize
    {
        public long Size => 0x400;

        public void Add(EmbrStm32G4Dma dma, int first) => controllers.Add((dma, first));

        public uint GetRequest(int channel) => config[channel] & 0x7F;

        public void Reset() => Array.Clear(config, 0, config.Length);

        public void OnGPIO(int number, bool value)
        {
            if(!value)
            {
                return;
            }
            foreach(var (dma, first) in controllers)
            {
                for(var n = 0; n < 8; n++)
                {
                    if(GetRequest(first + n) == (uint)number)
                    {
                        dma.Step(n);
                    }
                }
            }
        }

        public uint ReadDoubleWord(long offset) => offset / 4 < config.Length ? config[offset / 4] : 0;

        public void WriteDoubleWord(long offset, uint value)
        {
            if(offset / 4 < config.Length)
            {
                config[offset / 4] = value;
            }
        }

        private readonly uint[] config = new uint[16];
        private readonly List<(EmbrStm32G4Dma, int)> controllers = new List<(EmbrStm32G4Dma, int)>();
    }

    public class EmbrStm32G4Dma : EmbrStm32DmaBase
    {
        // `muxBase`: the DMAMUX channel of the first DMA channel, 0 for DMA1 and 8 for DMA2.
        public EmbrStm32G4Dma(IMachine machine, EmbrStm32Dmamux dmamux, int muxBase = 0) : base(machine)
        {
            this.dmamux = dmamux;
            this.muxBase = muxBase;
            dmamux.Add(this, muxBase);
        }

        public override uint ReadDoubleWord(long offset)
        {
            lock(Sync)
            {
                if(offset == Isr)
                {
                    var flags = 0U;
                    for(var i = 0; i < Count; i++)
                    {
                        flags |= ((Channels[i].Full ? 3U : 0) | (Channels[i].Half ? 5U : 0)) << (4 * i);   // With GIF
                    }
                    return flags;
                }
                if(!Find(offset, out var n, out var reg))
                {
                    return 0;
                }
                var c = Channels[n];
                switch(reg)
                {
                case 0x00: return c.Config | (c.Enabled ? 1U : 0);
                case 0x04: return c.Left;
                case 0x08: return c.Peripheral;
                case 0x0C: return c.Memory;
                default: return 0;
                }
            }
        }

        public override void WriteDoubleWord(long offset, uint value)
        {
            lock(Sync)
            {
                if(offset == Ifcr)
                {
                    for(var i = 0; i < Count; i++)
                    {
                        var clear = value >> (4 * i);
                        Channels[i].Full &= (clear & 3) == 0;   // CGIF clears all of them
                        Channels[i].Half &= (clear & 5) == 0;
                        UpdateIrq(i);
                    }
                    return;
                }
                if(!Find(offset, out var n, out var reg))
                {
                    return;
                }
                var c = Channels[n];
                switch(reg)
                {
                case 0x00:
                    Configure(n, c, value);
                    return;
                case 0x04:
                    if(!Refused(n, "CNDTR"))
                    {
                        c.Left = value & 0xFFFF;
                    }
                    return;
                case 0x08:
                    if(!Refused(n, "CPAR"))
                    {
                        c.Peripheral = value;
                    }
                    return;
                case 0x0C:
                    if(!Refused(n, "CMAR"))
                    {
                        c.Memory = value;
                    }
                    return;
                }
            }
        }

        protected override uint RequestOf(int n) => dmamux.GetRequest(muxBase + n);

        private void Configure(int n, Channel c, uint value)
        {
            var enable = (value & 1) != 0;
            if(c.Enabled && enable && ((value ^ c.Config) & ~InterruptEnables & ~1U) != 0)
            {
                this.Log(LogLevel.Error, "channel {0}: configuration changed while it is enabled", n);
            }
            c.Config = value & ~1U;
            c.FullInterrupt = (value & (1U << 1)) != 0;
            c.HalfInterrupt = (value & (1U << 2)) != 0;
            c.ToPeripheral = (value & (1U << 4)) != 0;
            c.Circular = (value & (1U << 5)) != 0;
            c.PeripheralIncrements = (value & (1U << 6)) != 0;
            c.MemoryIncrements = (value & (1U << 7)) != 0;
            c.PeripheralBytes = 1 << (int)((value >> 8) & 3);
            c.MemoryBytes = 1 << (int)((value >> 10) & 3);
            c.MemoryToMemory = (value & (1U << 14)) != 0;
            if(enable && !c.Enabled && c.Left != 0)
            {
                Start(n);
            }
            else if(!enable && c.Enabled)
            {
                Stop(n);
            }
            UpdateIrq(n);
        }

        private static bool Find(long offset, out int n, out long reg)
        {
            n = (int)((offset - FirstChannel) / ChannelSize);
            reg = (offset - FirstChannel) % ChannelSize;
            return offset >= FirstChannel && n < Count;
        }

        private const long Isr = 0x00, Ifcr = 0x04, FirstChannel = 0x08, ChannelSize = 0x14;
        private const uint InterruptEnables = 0x0E;

        private readonly EmbrStm32Dmamux dmamux;
        private readonly int muxBase;
    }
}
