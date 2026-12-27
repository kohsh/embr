//
// Embr twins: what every UART does on its wires, whatever its registers are.
//
//  - A byte takes its time to go out, at the baud rate that the program has set. Up to
//    TxDepth more wait behind it.
//  - Up to RxDepth received bytes wait for the program. One more is lost.
//  - The line knows when it has been quiet for QuietBits bit times.
//
using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Timers;
using Antmicro.Renode.Peripherals.UART;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public abstract class EmbrUartLine : UARTBase
    {
        protected EmbrUartLine(IMachine machine) : base(machine)
        {
            frame = OneShot(machine, "uart-frame", FrameSent);
            quiet = OneShot(machine, "uart-quiet", LineQuiet);
        }

        public override Bits StopBits => Bits.One;
        public override Parity ParityBit => Parity.None;

        public override void Reset()
        {
            base.Reset();
            lock(Sync)
            {
                received.Clear();
                waiting.Clear();
                Shifting = false;
                frame.Enabled = false;
                quiet.Enabled = false;
            }
        }

        // From the other end of the wire.
        public override void WriteChar(byte value)
        {
            lock(Sync)
            {
                var kept = received.Count < RxDepth;
                if(kept)
                {
                    received.Enqueue(value);
                }
                RestartQuiet();
                ByteCame(kept);
            }
        }

        // What the registers do about it. All are called with Sync held.
        protected abstract int RxDepth { get; }
        protected abstract int TxDepth { get; }
        protected abstract int QuietBits { get; }
        // A byte is in, or lost if not `kept`.
        protected abstract void ByteCame(bool kept);
        // There is room for one more, or all is sent.
        protected abstract void ByteWent();
        protected abstract void WentQuiet();

        protected override void CharWritten() { }
        protected override void QueueEmptied() { }

        protected int RxCount => received.Count;
        protected int TxCount => waiting.Count;
        protected bool Shifting { get; private set; }
        protected bool TxIdle => !Shifting && waiting.Count == 0;

        // The program reads a byte; 0 if there is none.
        protected byte Take() => received.Count > 0 ? received.Dequeue() : (byte)0;

        protected void DropReceived() => received.Clear();

        // The program writes a byte.
        protected void Send(byte value)
        {
            if(waiting.Count >= TxDepth)
            {
                this.Log(LogLevel.Error, "a byte is written although no more fit: it is lost");
                return;
            }
            waiting.Enqueue(value);
            Shift();
        }

        protected void RestartQuiet() => Run(quiet, QuietBits);

        protected void StopQuiet() => quiet.Enabled = false;

        // Asks for bytes until no more fit or none come.
        protected void Fill(Action request)
        {
            while(waiting.Count < TxDepth)
            {
                var before = asked;
                request();
                if(asked == before)
                {
                    return;
                }
            }
        }

        protected readonly object Sync = new object();

        private static LimitTimer OneShot(IMachine machine, string name, Action elapsed)
        {
            var timer = new LimitTimer(machine.ClockSource, TicksPerSecond, null, name, 1, Direction.Descending,
                enabled: false, workMode: WorkMode.OneShot, eventEnabled: true, autoUpdate: true);
            timer.LimitReached += elapsed;
            return timer;
        }

        private void Run(LimitTimer timer, int bits)
        {
            timer.Enabled = false;
            timer.Limit = Math.Max(1UL, (ulong)bits * TicksPerSecond / Math.Max(1U, BaudRate));
            timer.ResetValue();
            timer.Enabled = true;
        }

        private void Shift()
        {
            asked++;
            if(Shifting || waiting.Count == 0)
            {
                return;
            }
            shifted = waiting.Dequeue();
            Shifting = true;
            Run(frame, FrameBits);
        }

        private void FrameSent()
        {
            byte sent;
            lock(Sync)
            {
                sent = shifted;
                Shifting = false;
                Shift();
            }
            TransmitCharacter(sent);
            lock(Sync)
            {
                ByteWent();
            }
        }

        private void LineQuiet()
        {
            lock(Sync)
            {
                WentQuiet();
            }
        }

        private const int FrameBits = 10;
        private const long TicksPerSecond = 10000000;
        private readonly Queue<byte> received = new Queue<byte>();
        private readonly Queue<byte> waiting = new Queue<byte>();
        private readonly LimitTimer frame;
        private readonly LimitTimer quiet;
        private byte shifted;
        private ulong asked;
    }
}
