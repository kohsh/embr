//
// EmbrUartSocket.cs - A UART's wires on a TCP socket at 127.0.0.1: what
// `emulation CreateServerSocketTerminal <port> <name> false` and
// `connector Connect` do, but on any free port if asked, which Port then says.
// Register it with `@ none`:
//
//   uartSocket: Miscellaneous.EmbrUartSocket @ none
//       uart: usart1
//       port: -1        // any free one (the default); 0: none
//       name: "console" // for the log line (default: the UART's name)
//
// - Raw bytes both ways, 0x00 and 0xFF included: no telnet handling.
// - From the UART: kept for a client until it reads them, also those from
//   before the first client connected (as Renode's terminal keeps them). A
//   thread of its own sends them: a client that stops reading never holds the
//   emulation up. Up to 1 MiB waits; past that each new byte is lost, with a
//   warning in the log.
// - Into the UART: in the machine's time domain, as from Renode's terminal.
//   An EmbrUartLine (EmbrStm32Uart, EmbrEspUart, EmbrRp2350Uart) takes them
//   one frame at a time, at its baud rate; Renode's own UARTs (the STM32s'
//   console, STM32_UART) take each at once.
// - One client at a time: a new one takes the socket over, and the one
//   before is closed.
// - A reset of the machine leaves the connection alone, as a USB-to-serial
//   adapter's (Renode doesn't reset a peripheral `@ none`).
// - The log says "EmbrUartSocket for <name> listening on 127.0.0.1:<port>": a
//   runner learns the port from it, as this peripheral has no name in the
//   monitor. A UART from the same platform file has no name yet: give `name`.
//
using System;
using System.Collections.Generic;
using System.Net;
using System.Net.Sockets;
using System.Threading;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.UART;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrUartSocket : IPeripheral, IDisposable
    {
        public EmbrUartSocket(IMachine machine, IUART uart, int port = -1, string name = null)
        {
            this.machine = machine;
            this.uart = uart ?? throw new ArgumentException("EmbrUartSocket needs a uart");
            uart.CharReceived += FromUart;
            if(port == 0)
            {
                return;
            }
            try
            {
                listener = new TcpListener(IPAddress.Loopback, port < 0 ? 0 : port);
                listener.Start();
            }
            catch(Exception ex)
            {
                listener = null;
                this.Log(LogLevel.Warning, "EmbrUartSocket could not listen on port {0}: {1}", port, ex.Message);
                return;
            }
            running = true;
            new Thread(AcceptLoop) { IsBackground = true, Name = "EmbrUartSocketAccept" }.Start();
            new Thread(SendLoop) { IsBackground = true, Name = "EmbrUartSocketSend" }.Start();
            // A peripheral `@ none` has no name in the monitor: the log line says which UART.
            UartName = name ?? (machine.TryGetAnyName(uart, out var found) ? found : "?");
            this.Log(LogLevel.Info, "EmbrUartSocket for {0} listening on 127.0.0.1:{1}", UartName, Port);
        }

        // What the log line calls the UART: `name`, or the UART's own name.
        public string UartName { get; private set; } = "?";

        // The port listened on: 0 for none.
        public int Port => listener == null ? 0 : ((IPEndPoint)listener.LocalEndpoint).Port;

        // Bytes from the UART that wait for a client.
        public int Waiting
        {
            get
            {
                lock(sync)
                {
                    return toClient.Count;
                }
            }
        }

        public void Reset()
        {
            // The adapter isn't reset with the board.
        }

        public void Dispose()
        {
            running = false;
            uart.CharReceived -= FromUart;
            try { listener?.Stop(); } catch { }
            lock(sync)
            {
                Close(client);
                client = null;
                System.Threading.Monitor.PulseAll(sync);
            }
        }

        // On the machine's thread: never wait here.
        private void FromUart(byte value)
        {
            lock(sync)
            {
                if(toClient.Count >= MaxWaiting)
                {
                    if(!warnedFull)
                    {
                        warnedFull = true;
                        this.Log(LogLevel.Warning,
                            "EmbrUartSocket: {0} bytes wait for a client; the next are lost", MaxWaiting);
                    }
                    return;
                }
                toClient.Enqueue(value);
                System.Threading.Monitor.Pulse(sync);
            }
        }

        private void AcceptLoop()
        {
            while(running)
            {
                TcpClient next;
                try
                {
                    next = listener.AcceptTcpClient();
                }
                catch
                {
                    return;
                }
                next.NoDelay = true;
                lock(sync)
                {
                    Close(client);
                    client = next;
                    System.Threading.Monitor.PulseAll(sync);
                }
                new Thread(() => ReceiveLoop(next)) { IsBackground = true, Name = "EmbrUartSocketReceive" }.Start();
            }
        }

        private void ReceiveLoop(TcpClient mine)
        {
            var buffer = new byte[4096];
            try
            {
                var stream = mine.GetStream();
                while(running)
                {
                    var n = stream.Read(buffer, 0, buffer.Length);
                    if(n <= 0)
                    {
                        break;
                    }
                    for(var i = 0; i < n; i++)
                    {
                        // From outside of the emulation: Renode hands it to the UART in the
                        // machine's own time, between its time steps.
                        machine.HandleTimeDomainEvent<byte>(uart.WriteChar, buffer[i], false);
                    }
                }
            }
            catch
            {
            }
            lock(sync)
            {
                if(client == mine)
                {
                    Close(client);
                    client = null;
                }
            }
        }

        private void SendLoop()
        {
            var chunk = new byte[4096];
            while(running)
            {
                TcpClient to;
                int n;
                lock(sync)
                {
                    while(running && (client == null || toClient.Count == 0))
                    {
                        System.Threading.Monitor.Wait(sync, 500);
                    }
                    if(!running)
                    {
                        return;
                    }
                    to = client;
                    n = Math.Min(chunk.Length, toClient.Count);
                    for(var i = 0; i < n; i++)
                    {
                        chunk[i] = toClient.Dequeue();
                    }
                    warnedFull = false;
                }
                try
                {
                    // May wait while the client doesn't read: only this thread does.
                    to.GetStream().Write(chunk, 0, n);
                }
                catch
                {
                    lock(sync)
                    {
                        if(client == to)
                        {
                            Close(client);
                            client = null;
                        }
                    }
                }
            }
        }

        private static void Close(TcpClient c)
        {
            try { c?.Close(); } catch { }
        }

        private const int MaxWaiting = 1 << 20;

        private readonly IMachine machine;
        private readonly IUART uart;
        private readonly TcpListener listener;
        private readonly object sync = new object();
        private readonly Queue<byte> toClient = new Queue<byte>();
        private TcpClient client;
        private volatile bool running;
        private bool warnedFull;
    }
}
