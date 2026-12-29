//
// EmbrPanelBridge.cs - The localhost TCP bridge between a board's front
// panel and embr::sim_panel: it streams an EmbrSt7789.cs framebuffer, a
// status LED and a backlight level out, and takes knob turns and presses in
// for up to four EmbrQuadEncoder.cs encoders.
//
// Out, about 30 times a second while something changed:
//   'V' 'F' led backlight% width(u16 LE) height(u16 LE) RGB565 pixels (LE)
// In, four bytes a command:
//   'E' encoder detents(s8) 0   turn encoder 1-4
//   'B' encoder pressed 0       hold or release its switch
//   'P' encoder tens-of-ms 0    press it for that much virtual time
//
// GPIO input 0 is the status LED ($ledActiveLow: lit when low). The
// backlight is read from a register at $backlightAddress (a PWM duty
// register holding 0..$backlightMax; 0 for none, which reads as 100%).
// Register it with `@ none`; the display and encoders are named in the
// platform file. `port: -1` takes any free port: Port and the log line
// ("EmbrPanelBridge listening on 127.0.0.1:<port>") say which; 0: none.
//
using System;
using System.Net;
using System.Net.Sockets;
using System.Threading;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrPanelBridge : IGPIOReceiver, IDisposable
    {
        private readonly IMachine machine;
        private readonly EmbrSt7789 display;
        private readonly EmbrQuadEncoder[] encoders;
        private readonly ulong backlightAddress;
        private readonly uint backlightMax;
        private readonly bool ledActiveLow;

        private volatile bool ledOn;
        private volatile bool forceSend;

        private TcpListener tcpListener;
        private volatile bool running;
        private readonly object clientLock = new object();
        private TcpClient activeClient;
        private NetworkStream activeStream;

        public EmbrPanelBridge(IMachine machine, EmbrSt7789 display, int port = 9100,
            EmbrQuadEncoder encoder1 = null, EmbrQuadEncoder encoder2 = null,
            EmbrQuadEncoder encoder3 = null, EmbrQuadEncoder encoder4 = null,
            ulong backlightAddress = 0, uint backlightMax = 100, bool ledActiveLow = true)
        {
            this.machine = machine;
            this.display = display ?? throw new ArgumentException("EmbrPanelBridge needs a display");
            encoders = new[] { encoder1, encoder2, encoder3, encoder4 };
            this.backlightAddress = backlightAddress;
            this.backlightMax = backlightMax == 0 ? 100 : backlightMax;
            this.ledActiveLow = ledActiveLow;
            if (port != 0)
            {
                StartTcpServer(port);
            }
        }

        // The port listened on: 0 for none.
        public int Port => tcpListener == null ? 0 : ((IPEndPoint)tcpListener.LocalEndpoint).Port;

        public bool LedOn => ledOn;

        public void Reset()
        {
        }

        public void OnGPIO(int number, bool value)
        {
            if (number != 0)
            {
                return;
            }
            bool next = value != ledActiveLow;
            if (next != ledOn)
            {
                ledOn = next;
                forceSend = true;
            }
        }

        public bool IsLedOn() => ledOn;

        public void Dispose()
        {
            running = false;
            try { tcpListener?.Stop(); } catch { }
            lock (clientLock)
            {
                CloseClientLocked();
            }
        }

        private EmbrQuadEncoder Encoder(int id)
        {
            return (id >= 1 && id <= encoders.Length) ? encoders[id - 1] : null;
        }

        private byte ReadBacklightPercent()
        {
            if (backlightAddress == 0)
            {
                return 100;
            }
            try
            {
                uint duty = Math.Min(machine.SystemBus.ReadDoubleWord(backlightAddress), backlightMax);
                return (byte)(duty * 100 / backlightMax);
            }
            catch
            {
                return 100;
            }
        }

        private void StartTcpServer(int port)
        {
            try
            {
                tcpListener = new TcpListener(IPAddress.Loopback, port < 0 ? 0 : port);
                tcpListener.Start();
                running = true;
                new Thread(AcceptLoop) { IsBackground = true, Name = "EmbrPanelAccept" }.Start();
                new Thread(StreamLoop) { IsBackground = true, Name = "EmbrPanelStream" }.Start();
                this.Log(LogLevel.Info, "EmbrPanelBridge listening on 127.0.0.1:{0}", Port);
            }
            catch (Exception ex)
            {
                tcpListener = null;
                this.Log(LogLevel.Warning, "EmbrPanelBridge could not listen on port {0}: {1}", port, ex.Message);
            }
        }

        private void AcceptLoop()
        {
            while (running)
            {
                try
                {
                    var client = tcpListener.AcceptTcpClient();
                    client.NoDelay = true;
                    foreach (var encoder in encoders)
                    {
                        encoder?.Sync();
                    }
                    lock (clientLock)
                    {
                        CloseClientLocked();
                        activeClient = client;
                        activeStream = client.GetStream();
                        forceSend = true;
                    }
                    this.Log(LogLevel.Info, "embr::sim_panel connected");
                    ReadClientCommands(client);
                }
                catch
                {
                    if (!running)
                    {
                        break;
                    }
                    Thread.Sleep(50);
                }
            }
        }

        private void ReadClientCommands(TcpClient client)
        {
            var buf = new byte[4];
            try
            {
                var stream = client.GetStream();
                while (running && client.Connected)
                {
                    int got = 0;
                    while (got < 4)
                    {
                        int n = stream.Read(buf, got, 4 - got);
                        if (n <= 0)
                        {
                            return;
                        }
                        got += n;
                    }
                    var encoder = Encoder(buf[1]);
                    if (encoder == null)
                    {
                        continue;
                    }
                    switch ((char)buf[0])
                    {
                        case 'E':
                            encoder.Turn(unchecked((sbyte)buf[2]));
                            break;
                        case 'B':
                            encoder.SetPressed(buf[2] != 0);
                            break;
                        case 'P':
                            encoder.Pulse(buf[2] * 10);
                            break;
                    }
                }
            }
            catch
            {
                // The client went away.
            }
            finally
            {
                lock (clientLock)
                {
                    if (ReferenceEquals(activeClient, client))
                    {
                        CloseClientLocked();
                    }
                }
            }
        }

        private void StreamLoop()
        {
            int w = display.LcdWidth;
            int h = display.LcdHeight;
            byte[] packet = new byte[8 + w * h * 2];
            byte lastBacklight = 255;
            bool lastLed = false;
            while (running)
            {
                Thread.Sleep(33);
                byte bl = ReadBacklightPercent();
                bool led = ledOn;
                // A frame goes out when anything in it changed: the pixels,
                // the backlight or the LED (an LED-only change would
                // otherwise wait for the next redraw).
                if (!display.Dirty && !forceSend && bl == lastBacklight && led == lastLed)
                {
                    continue;
                }
                NetworkStream stream;
                lock (clientLock)
                {
                    stream = activeStream;
                    if (stream != null)
                    {
                        // Under the lock: a client that connects from here on
                        // asks for a frame of its own.
                        forceSend = false;
                    }
                }
                if (stream == null)
                {
                    continue;
                }
                lastBacklight = bl;
                lastLed = led;
                packet[0] = (byte)'V';
                packet[1] = (byte)'F';
                packet[2] = led ? (byte)1 : (byte)0;
                packet[3] = bl;
                packet[4] = (byte)(w & 0xFF);
                packet[5] = (byte)((w >> 8) & 0xFF);
                packet[6] = (byte)(h & 0xFF);
                packet[7] = (byte)((h >> 8) & 0xFF);
                display.CopyFrame(packet, 8);
                try
                {
                    stream.Write(packet, 0, packet.Length);
                }
                catch
                {
                    // That client went away. Another may have taken its place
                    // meanwhile, and has to stay.
                    lock (clientLock)
                    {
                        if (ReferenceEquals(activeStream, stream))
                        {
                            CloseClientLocked();
                        }
                    }
                }
            }
        }

        private void CloseClientLocked()
        {
            try { activeStream?.Dispose(); } catch { }
            try { activeClient?.Close(); } catch { }
            activeStream = null;
            activeClient = null;
        }
    }
}
