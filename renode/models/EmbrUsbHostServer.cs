//
// EmbrUsbHostServer.cs — Shared emulated USB host, CDC-ACM enumeration and
// descriptor validation, TCP command/data server (latest-writer-wins data port
// ownership), and reset/power-cycle control for Embr USB device models.
//
// Used by EmbrUsbOtgFs.cs (Synopsys DWC2: STM32F4, ESP32-P4, ESP32-S3),
// EmbrStm32UsbFs.cs (STM32G4 PMA), and EmbrRp2350Usb.cs (RP2350 DPRAM).
//
// StartSockets(dataPort, commandPort): a port of -1 takes any free one, so that
// two emulators can run side by side; DataPort and CommandPort say which. 0: none.
//
// Command socket (`commandPort`), one line each, answered with:
//   "configured=<0|1> dtr=<0|1> suspended=<0|1> configurations=<N>"
//   (configurations: how often the device has been configured, so that a tool can wait for the
//   next enumeration as an event, even one that came and went before it looked)
// Commands:
//   state | open | close | touch | suspend | resume | reset | powercycle | descriptors
//   time: answered with "time_us=<the machine's emulated time in microseconds>" at once,
//         without waiting for the machine (a host tool's limits can follow emulated time)
//
using System;
using System.Collections.Generic;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Threading;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public interface IEmbrUsbHostDevice
    {
        int Ep0MaxPacketSize { get; }
        int DataOutEndpoint { get; }
        int BulkMaxPacketSize { get; }

        bool IsDeviceAttachedByFirmware();
        bool HasPendingRxForFirmware();
        bool IsEp0Stalled();
        bool IsEp0OutArmed();
        bool IsDataOutArmed(out uint maxBytes);

        void OnHostBusReset();
        void OnHostSuspend();
        void OnHostWakeup();
        void OnHostSetup(byte[] setup);
        void OnHostOutData(int ep, byte[] data);
        void OnHostOutZlp(int ep);
        void TryFlushDeviceInEndpoints();
        void UpdateInterrupts();
    }

    public sealed class EmbrUsbHostServer : IDisposable
    {
        private enum Stage { Setup, DataIn, DataOut, StatusIn, StatusOut }

        private sealed class ControlTransfer
        {
            public string Name;
            public byte[] Setup;
            public byte[] OutData;
            public Action<byte[]> Done;
            public Stage Stage;
            public readonly List<byte> In = new List<byte>();
            public int Waited;
        }

        private readonly IMachine machine;
        private readonly IPeripheral parent;
        private readonly IEmbrUsbHostDevice device;
        private readonly object sync;

        private readonly Queue<ControlTransfer> controls = new Queue<ControlTransfer>();
        private ControlTransfer current;
        private bool attached;
        private bool suspended;
        private bool configured;
        private uint configurations;
        private bool dtr;
        private bool ticking;
        private int attachCountdown = -1;
        private readonly Queue<byte> toDevice = new Queue<byte>();

        private TcpListener dataListener;
        private TcpListener commandListener;
        private NetworkStream dataStream;
        private readonly List<NetworkStream> dataOwners = new List<NetworkStream>();
        private bool powerCyclePending;
        private volatile bool running;

        public EmbrUsbHostServer(
            IMachine machine,
            IPeripheral parent,
            IEmbrUsbHostDevice device,
            object sync)
        {
            this.machine = machine ?? throw new ArgumentNullException(nameof(machine));
            this.parent = parent ?? throw new ArgumentNullException(nameof(parent));
            this.device = device ?? throw new ArgumentNullException(nameof(device));
            this.sync = sync ?? throw new ArgumentNullException(nameof(sync));
        }

        public ulong ResetCauseAddress { get; set; } = 0x60000004;
        public ulong RamBase { get; set; } = 0x20000000;
        public uint RamSize { get; set; } = 0x20000;
        public uint ResetCausePin { get; set; } = 0x04000000;
        public uint ResetCausePower { get; set; } = 0x0A000000;
        public bool ValidateCapturedDescriptors { get; set; } = true;

        public bool Attached => attached;
        public bool Suspended => suspended;
        public bool Configured => configured;
        public bool Dtr => dtr;

        public byte[] CapturedDeviceDescriptor { get; private set; } = new byte[0];
        public byte[] CapturedConfigDescriptor { get; private set; } = new byte[0];
        public string CapturedManufacturerString { get; private set; } = string.Empty;
        public string CapturedProductString { get; private set; } = string.Empty;
        public string CapturedSerialString { get; private set; } = string.Empty;
        public ushort CapturedVendorId { get; private set; }
        public ushort CapturedProductId { get; private set; }
        public bool DescriptorAssertionsValid { get; private set; }
        public string DescriptorError { get; private set; } = string.Empty;

        public void StartSockets(int dataPort, int commandPort)
        {
            running = true;
            dataListener = Listen(dataPort, DataLoop, "EmbrUsbData");
            commandListener = Listen(commandPort, CommandLoop, "EmbrUsbCommand");
        }

        // The ports listened on, once StartSockets() has run: 0 for none.
        public int DataPort => Bound(dataListener);
        public int CommandPort => Bound(commandListener);

        private static int Bound(TcpListener listener)
        {
            return listener == null ? 0 : ((IPEndPoint)listener.LocalEndpoint).Port;
        }

        public void Reset()
        {
            lock (sync)
            {
                controls.Clear();
                current = null;
                attached = false;
                suspended = false;
                configured = false;
                dtr = false;
                attachCountdown = -1;
                toDevice.Clear();
                ClearCapturedDescriptors();
            }

            if (powerCyclePending)
            {
                // The machine is stopped here: power loss takes SRAM with it.
                powerCyclePending = false;
                if (RamSize > 0)
                {
                    machine.SystemBus.WriteBytes(new byte[RamSize], RamBase);
                }
            }
        }

        public void Dispose()
        {
            running = false;
            try { dataListener?.Stop(); } catch (Exception) { }
            try { commandListener?.Stop(); } catch (Exception) { }
            lock (sync)
            {
                foreach (NetworkStream owner in dataOwners)
                {
                    try { owner.Close(); } catch (Exception) { }
                }
                dataOwners.Clear();
                dataStream = null;
            }
        }

        public void StartTicking()
        {
            if (ticking)
            {
                return;
            }
            ticking = true;
            machine.ScheduleAction(TimeInterval.FromMilliseconds(1), _ => Tick());
        }

        public void NotifyEp0In(byte[] data)
        {
            if (current == null)
            {
                return;
            }
            if (current.Stage == Stage.DataIn)
            {
                current.In.AddRange(data);
                int len = current.Setup[6] | (current.Setup[7] << 8);
                if (data.Length < device.Ep0MaxPacketSize || current.In.Count >= len)
                {
                    current.Stage = Stage.StatusOut;
                }
            }
            else if (current.Stage == Stage.StatusIn && data.Length == 0)
            {
                FinishControl(true);
            }
        }

        public void SendToHost(byte[] data)
        {
            if (data == null || data.Length == 0 || dataStream == null)
            {
                return;
            }
            try
            {
                dataStream.Write(data, 0, data.Length);
            }
            catch (Exception)
            {
                // DataLoop sees the close.
            }
        }

        public void OpenPort()
        {
            Enqueue("SET_LINE_CODING", new byte[] { 0x21, 0x20, 0, 0, 0, 0, 0x07, 0 },
                new byte[] { 0x00, 0xC2, 0x01, 0x00, 0x00, 0x00, 0x08 });
            Enqueue("SET_CONTROL_LINE_STATE(DTR)", new byte[] { 0x21, 0x22, 0x03, 0, 0, 0, 0, 0 },
                null, _ => dtr = true);
        }

        public void ClosePort()
        {
            Enqueue("SET_CONTROL_LINE_STATE(0)", new byte[] { 0x21, 0x22, 0x00, 0, 0, 0, 0, 0 },
                null, _ => dtr = false);
        }

        public void TouchPort()
        {
            Enqueue("SET_LINE_CODING(1200)", new byte[] { 0x21, 0x20, 0, 0, 0, 0, 0x07, 0 },
                new byte[] { 0xB0, 0x04, 0x00, 0x00, 0x00, 0x00, 0x08 });
            Enqueue("SET_CONTROL_LINE_STATE(DTR)", new byte[] { 0x21, 0x22, 0x03, 0, 0, 0, 0, 0 },
                null, _ => dtr = true);
            ClosePort();
        }

        private void ClearCapturedDescriptors()
        {
            CapturedDeviceDescriptor = new byte[0];
            CapturedConfigDescriptor = new byte[0];
            CapturedManufacturerString = string.Empty;
            CapturedProductString = string.Empty;
            CapturedSerialString = string.Empty;
            CapturedVendorId = 0;
            CapturedProductId = 0;
            DescriptorAssertionsValid = false;
            DescriptorError = string.Empty;
        }

        private void Enqueue(
            string name,
            byte[] setup,
            byte[] outData = null,
            Action<byte[]> done = null)
        {
            controls.Enqueue(new ControlTransfer
            {
                Name = name,
                Setup = setup,
                OutData = outData,
                Done = done,
            });
        }

        private void Enumerate()
        {
            ClearCapturedDescriptors();
            Enqueue("GET_DESCRIPTOR(device)",
                new byte[] { 0x80, 0x06, 0x00, 0x01, 0, 0, 0x40, 0 },
                null,
                OnDeviceDescriptorCaptured);
        }

        private void OnDeviceDescriptorCaptured(byte[] data)
        {
            CapturedDeviceDescriptor = (byte[])data.Clone();
            byte iMfr = 0;
            byte iProd = 0;
            byte iSer = 0;
            if (data.Length >= 18)
            {
                CapturedVendorId = (ushort)(data[8] | (data[9] << 8));
                CapturedProductId = (ushort)(data[10] | (data[11] << 8));
                iMfr = data[14];
                iProd = data[15];
                iSer = data[16];
            }

            Enqueue("SET_ADDRESS", new byte[] { 0x00, 0x05, 0x07, 0, 0, 0, 0, 0 });
            Enqueue("GET_DESCRIPTOR(config, 9)", new byte[] { 0x80, 0x06, 0x00, 0x02, 0, 0, 0x09, 0 });
            Enqueue("GET_DESCRIPTOR(config)",
                new byte[] { 0x80, 0x06, 0x00, 0x02, 0, 0, 0xFF, 0 },
                null,
                cfg => CapturedConfigDescriptor = (byte[])cfg.Clone());

            Enqueue("GET_DESCRIPTOR(string, 0)", new byte[] { 0x80, 0x06, 0x00, 0x03, 0x00, 0x00, 0xFF, 0x00 });
            if (iMfr != 0)
            {
                Enqueue($"GET_DESCRIPTOR(string, {iMfr})",
                    new byte[] { 0x80, 0x06, iMfr, 0x03, 0x09, 0x04, 0xFF, 0x00 },
                    null,
                    s => CapturedManufacturerString = DecodeUsbStringDescriptor(s));
            }
            if (iProd != 0)
            {
                Enqueue($"GET_DESCRIPTOR(string, {iProd})",
                    new byte[] { 0x80, 0x06, iProd, 0x03, 0x09, 0x04, 0xFF, 0x00 },
                    null,
                    s => CapturedProductString = DecodeUsbStringDescriptor(s));
            }
            if (iSer != 0)
            {
                Enqueue($"GET_DESCRIPTOR(string, {iSer})",
                    new byte[] { 0x80, 0x06, iSer, 0x03, 0x09, 0x04, 0xFF, 0x00 },
                    null,
                    s => CapturedSerialString = DecodeUsbStringDescriptor(s));
            }

            Enqueue("SET_CONFIGURATION(1)",
                new byte[] { 0x00, 0x09, 0x01, 0, 0, 0, 0, 0 },
                null,
                _ => OnSetConfigurationDone(iProd, iSer));
        }

        private void OnSetConfigurationDone(byte iProd, byte iSer)
        {
            if (!ValidateDescriptors(iProd, iSer, out string error))
            {
                DescriptorAssertionsValid = false;
                DescriptorError = error;
                parent.Log(LogLevel.Error, "USB host descriptor assertion failed: {0}", error);
                if (ValidateCapturedDescriptors)
                {
                    configured = false;
                    return;
                }
            }
            else
            {
                DescriptorAssertionsValid = true;
                DescriptorError = string.Empty;
                parent.Log(LogLevel.Info,
                    "USB host enumerated VID=0x{0:X4} PID=0x{1:X4} product=\"{2}\" serial=\"{3}\"",
                    CapturedVendorId, CapturedProductId, CapturedProductString, CapturedSerialString);
            }
            configured = true;
            configurations++;
        }

        private bool ValidateDescriptors(byte iProd, byte iSer, out string error)
        {
            if (CapturedDeviceDescriptor.Length < 18 ||
                CapturedDeviceDescriptor[0] < 18 ||
                CapturedDeviceDescriptor[1] != 0x01)
            {
                error = $"invalid device descriptor (len={CapturedDeviceDescriptor.Length})";
                return false;
            }
            if (CapturedVendorId == 0 || CapturedProductId == 0)
            {
                error = $"zero VID/PID (VID=0x{CapturedVendorId:X4} PID=0x{CapturedProductId:X4})";
                return false;
            }
            if (CapturedConfigDescriptor.Length < 9 || CapturedConfigDescriptor[1] != 0x02)
            {
                error = $"invalid config descriptor (len={CapturedConfigDescriptor.Length})";
                return false;
            }
            int totalLen = CapturedConfigDescriptor[2] | (CapturedConfigDescriptor[3] << 8);
            if (totalLen < 9 || CapturedConfigDescriptor.Length < totalLen)
            {
                error = $"truncated config descriptor (got {CapturedConfigDescriptor.Length}, wTotalLength={totalLen})";
                return false;
            }
            if (iProd != 0 && string.IsNullOrWhiteSpace(CapturedProductString))
            {
                error = "empty product string descriptor";
                return false;
            }
            if (iSer != 0 && string.IsNullOrWhiteSpace(CapturedSerialString))
            {
                error = "empty serial string descriptor";
                return false;
            }
            error = string.Empty;
            return true;
        }

        private static string DecodeUsbStringDescriptor(byte[] desc)
        {
            if (desc == null || desc.Length < 2 || desc[1] != 0x03)
            {
                return string.Empty;
            }
            int totalLen = Math.Min(desc.Length, desc[0]);
            if (totalLen <= 2)
            {
                return string.Empty;
            }
            int byteCount = (totalLen - 2) & ~1;
            return Encoding.Unicode.GetString(desc, 2, byteCount);
        }

        private void RunControl()
        {
            if (current == null)
            {
                if (controls.Count == 0 || device.HasPendingRxForFirmware())
                {
                    return;
                }
                current = controls.Dequeue();
                device.OnHostSetup(current.Setup);
                int len = current.Setup[6] | (current.Setup[7] << 8);
                bool isIn = (current.Setup[0] & 0x80) != 0;
                current.Stage = len == 0 ? Stage.StatusIn : (isIn ? Stage.DataIn : Stage.DataOut);
                return;
            }
            if (device.IsEp0Stalled())
            {
                parent.Log(LogLevel.Debug, "USB host: {0} stalled", current.Name);
                FinishControl(false);
                return;
            }
            if (current.Stage == Stage.DataOut && device.IsEp0OutArmed() && !device.HasPendingRxForFirmware())
            {
                device.OnHostOutData(0, current.OutData ?? new byte[0]);
                current.Stage = Stage.StatusIn;
            }
            else if (current.Stage == Stage.StatusOut && device.IsEp0OutArmed() && !device.HasPendingRxForFirmware())
            {
                device.OnHostOutZlp(0);
                FinishControl(true);
                return;
            }
            if (++current.Waited > 500)
            {
                parent.Log(LogLevel.Warning, "USB host: {0} timed out in {1}", current.Name, current.Stage);
                FinishControl(false);
            }
        }

        private void FinishControl(bool ok)
        {
            ControlTransfer done = current;
            current = null;
            if (ok)
            {
                parent.Log(LogLevel.Debug, "USB host: {0} done", done.Name);
                done.Done?.Invoke(done.In.ToArray());
            }
        }

        private void Tick()
        {
            lock (sync)
            {
                if (!attached)
                {
                    bool connectedByFirmware = device.IsDeviceAttachedByFirmware();
                    if (connectedByFirmware && attachCountdown < 0)
                    {
                        attachCountdown = 5;
                    }
                    if (attachCountdown > 0 && --attachCountdown == 0)
                    {
                        attached = true;
                        device.OnHostBusReset();
                        Enumerate();
                    }
                }
                else if (!suspended)
                {
                    RunControl();
                    MoveBulk();
                }
                device.UpdateInterrupts();
            }
            machine.ScheduleAction(TimeInterval.FromMicroseconds(BulkSlotUs), _ => BulkSlot(BulkSlotsPerFrame - 1));
            machine.ScheduleAction(TimeInterval.FromMilliseconds(1), _ => Tick());
        }

        // A full-speed bus carries up to 19 bulk packets of 64 bytes in a frame: one slot for each,
        // after the frame's own. The firmware takes each packet before the next comes, as on the bus,
        // where the host tries again until the endpoint takes it.
        private void BulkSlot(int left)
        {
            lock (sync)
            {
                if (attached && !suspended)
                {
                    MoveBulk();
                    device.UpdateInterrupts();
                }
            }
            if (left > 1)
            {
                machine.ScheduleAction(TimeInterval.FromMicroseconds(BulkSlotUs), _ => BulkSlot(left - 1));
            }
        }

        private void MoveBulk()
        {
            if (configured && device.IsDataOutArmed(out uint maxBytes) && !device.HasPendingRxForFirmware())
            {
                int n = Math.Min(device.BulkMaxPacketSize, toDevice.Count);
                n = (int)Math.Min(n, maxBytes);
                if (n > 0)
                {
                    byte[] pkt = new byte[n];
                    for (int i = 0; i < n; i++)
                    {
                        pkt[i] = toDevice.Dequeue();
                    }
                    device.OnHostOutData(device.DataOutEndpoint, pkt);
                }
            }
            device.TryFlushDeviceInEndpoints();
        }

        private const int BulkSlotsPerFrame = 19;
        private const int BulkSlotUs = 50;

        private string RunCommand(string cmd)
        {
            if (cmd == "time")
            {
                // Not through the machine's sync point: when the emulation stands still, that is
                // when a tool needs to know.
                return $"time_us={(ulong)machine.ElapsedVirtualTime.TimeElapsed.TotalMicroseconds}";
            }
            var doneEv = new ManualResetEventSlim(false);
            uint resetCause = 0;
            bool queryDescriptors = cmd == "descriptors";
            machine.LocalTimeSource.ExecuteInNearestSyncedState(_ =>
            {
                lock (sync)
                {
                    switch (cmd)
                    {
                        case "suspend":
                            if (attached && !suspended)
                            {
                                suspended = true;
                                device.OnHostSuspend();
                            }
                            break;
                        case "resume":
                            Resume();
                            break;
                        case "open":
                            Resume();
                            OpenPort();
                            break;
                        case "close":
                            ClosePort();
                            break;
                        case "touch":
                            Resume();
                            TouchPort();
                            break;
                        case "reset":
                            resetCause = ResetCausePin;
                            break;
                        case "powercycle":
                            resetCause = ResetCausePower;
                            powerCyclePending = true;
                            break;
                    }
                    device.UpdateInterrupts();
                }
                doneEv.Set();
            });
            doneEv.Wait(TimeSpan.FromSeconds(5));
            if (resetCause != 0)
            {
                if (ResetCauseAddress != 0)
                {
                    machine.SystemBus.WriteDoubleWord(ResetCauseAddress, resetCause);
                }
                machine.RequestReset();
            }
            lock (sync)
            {
                if (queryDescriptors)
                {
                    return $"vid=0x{CapturedVendorId:X4} pid=0x{CapturedProductId:X4} " +
                           $"manufacturer=\"{CapturedManufacturerString}\" " +
                           $"product=\"{CapturedProductString}\" " +
                           $"serial=\"{CapturedSerialString}\" " +
                           $"valid={(DescriptorAssertionsValid ? 1 : 0)}";
                }
                return $"configured={(configured ? 1 : 0)} dtr={(dtr ? 1 : 0)} suspended={(suspended ? 1 : 0)} " +
                       $"configurations={configurations}";
            }
        }

        private void Resume()
        {
            if (suspended)
            {
                suspended = false;
                device.OnHostWakeup();
            }
        }

        private TcpListener Listen(int port, Action<TcpClient> serve, string name)
        {
            if (port == 0)
            {
                return null;
            }
            try
            {
                var listener = new TcpListener(IPAddress.Loopback, port < 0 ? 0 : port);
                listener.Start();
                new Thread(() =>
                {
                    while (running)
                    {
                        try
                        {
                            TcpClient c = listener.AcceptTcpClient();
                            c.NoDelay = true;
                            new Thread(() => serve(c)) { IsBackground = true, Name = name }.Start();
                        }
                        catch (Exception)
                        {
                            if (!running)
                            {
                                return;
                            }
                        }
                    }
                }) { IsBackground = true, Name = name + "Accept" }.Start();
                parent.Log(LogLevel.Info, "{0} listening on 127.0.0.1:{1}", name, Bound(listener));
                return listener;
            }
            catch (Exception ex)
            {
                parent.Log(LogLevel.Warning, "Could not listen on port {0}: {1}", port, ex.Message);
                return null;
            }
        }

        private void DataLoop(TcpClient c)
        {
            NetworkStream s = c.GetStream();
            lock (sync)
            {
                dataOwners.Add(s);
                dataStream = s;
                toDevice.Clear();
            }
            var buf = new byte[1024];
            try
            {
                int n;
                while (running && (n = s.Read(buf, 0, buf.Length)) > 0)
                {
                    lock (sync)
                    {
                        if (dataStream != s)
                        {
                            continue;
                        }
                        for (int i = 0; i < n; i++)
                        {
                            toDevice.Enqueue(buf[i]);
                        }
                    }
                }
            }
            catch (Exception)
            {
            }
            lock (sync)
            {
                dataOwners.Remove(s);
                if (dataStream == s)
                {
                    dataStream = dataOwners.Count > 0 ? dataOwners[dataOwners.Count - 1] : null;
                    toDevice.Clear();
                }
            }
            c.Close();
        }

        private void CommandLoop(TcpClient c)
        {
            try
            {
                using (var reader = new StreamReader(c.GetStream(), Encoding.ASCII))
                using (var writer = new StreamWriter(c.GetStream(), Encoding.ASCII) { AutoFlush = true, NewLine = "\n" })
                {
                    string line;
                    while (running && (line = reader.ReadLine()) != null)
                    {
                        writer.WriteLine(RunCommand(line.Trim()));
                    }
                }
            }
            catch (Exception)
            {
            }
            c.Close();
        }
    }
}
