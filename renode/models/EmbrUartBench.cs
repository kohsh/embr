//
// Embr twins: whoever is at the other end of a UART in examples/uart_dma.
//
// It keeps its own time: its bytes come at its own baud rate, whether the program is
// ready or not, and a chip that is set to another rate is an error. The program asks for
// a step with one letter. Bytes both ways follow one sequence, so that a lost, doubled or
// swapped byte is seen.
//
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Timers;
using Antmicro.Renode.Peripherals.UART;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrUartBench : IPeripheral
    {
        public EmbrUartBench(IMachine machine, IUART uart)
        {
            this.machine = machine;
            this.uart = uart;
            uart.CharReceived += Heard;
            next = new LimitTimer(machine.ClockSource, TicksPerSecond, this, "bench", 1, Direction.Descending,
                enabled: false, workMode: WorkMode.OneShot, eventEnabled: true, autoUpdate: true);
            next.LimitReached += SendNext;
        }

        public void Reset()
        {
            next.Enabled = false;
            bursts = null;
            replyLeft = 0;
            cutOff = false;
        }

        private void Heard(byte value)
        {
            lock(sync)
            {
                if(replyLeft > 0)
                {
                    if(value != Sequence(replyAt))
                    {
                        wrong++;
                    }
                    if(++replyAt == 1)
                    {
                        firstAt = Now;
                    }
                    if(cutOff)
                    {
                        Wait(QuietTicks);
                    }
                    if(--replyLeft == 0)
                    {
                        this.Log(LogLevel.Info, "reply of {0} bytes, {1} wrong, in {2} us", replyAt, wrong,
                            (ulong)(Now - firstAt));
                    }
                    return;
                }
                switch((char)value)
                {
                case 's': // slow
                    Play(115200, 0, 65536);
                    break;
                case 'f': // fast, both ways at once
                    Expect(4096);
                    Play(1000000, 0, 65536);
                    break;
                case 'p': // pauses
                    Play(1000000, 3000, 1, 7, 19, 64, 137);
                    break;
                case 'o': // more than the ring has
                    Play(1000000, 0, 612);
                    break;
                case 'b': // byte by byte
                    Play(1000000, 0, 50);
                    break;
                case 'c': // a reply that is cut off
                    Expect(4096);
                    cutOff = true;
                    break;
                default:
                    this.Log(LogLevel.Error, "asked for 0x{0:X2}", value);
                    break;
                }
            }
        }

        private void Expect(int bytes)
        {
            replyLeft = bytes;
            replyAt = 0;
            wrong = 0;
        }

        private void Play(uint rate, uint pauseUs, params int[] sizes)
        {
            var off = Math.Abs((double)uart.BaudRate - rate) / rate;
            if(off > 0.02)
            {
                this.Log(LogLevel.Error, "the chip is at {0} baud, the bench at {1}", uart.BaudRate, rate);
            }
            this.Log(LogLevel.Info, "{0} bytes at {1} baud", string.Join(" ", sizes), rate);
            byteTicks = 10UL * TicksPerSecond / rate;
            pauseTicks = pauseUs * (ulong)(TicksPerSecond / 1000000);
            bursts = sizes;
            burst = 0;
            inBurst = 0;
            at = 0;
            Wait(10 * byteTicks);
        }

        private void SendNext()
        {
            byte value;
            lock(sync)
            {
                if(cutOff)
                {
                    this.Log(LogLevel.Info, "reply cut off after {0} bytes, {1} wrong", replyAt, wrong);
                    cutOff = false;
                    replyLeft = 0;
                    return;
                }
                if(bursts == null)
                {
                    return;
                }
                value = Sequence(at++);
                inBurst++;
                if(inBurst < bursts[burst])
                {
                    Wait(byteTicks);
                }
                else if(++burst < bursts.Length)
                {
                    inBurst = 0;
                    Wait(byteTicks + pauseTicks);
                }
                else
                {
                    bursts = null;
                }
            }
            uart.WriteChar(value);
        }

        private void Wait(ulong ticks)
        {
            next.Enabled = false;
            next.Limit = ticks;
            next.ResetValue();
            next.Enabled = true;
        }

        private double Now => machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds;

        // As s_sequence() in examples/uart_dma/main.c.
        private static byte Sequence(int n) => (byte)((n * 73) ^ (n >> 5) ^ (n >> 11) ^ 0xA5);

        private const long TicksPerSecond = 10000000;
        private const ulong QuietTicks = TicksPerSecond / 500; // 2 ms
        private readonly object sync = new object();
        private readonly IMachine machine;
        private readonly IUART uart;
        private readonly LimitTimer next;
        private int[] bursts;
        private int burst, inBurst, at;
        private ulong byteTicks, pauseTicks;
        private int replyLeft, replyAt, wrong;
        private double firstAt;
        private bool cutOff;
    }
}
