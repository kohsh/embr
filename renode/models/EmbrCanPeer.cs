//
// EmbrCanPeer.cs - Second CAN node on a Renode CANHub for end-to-end tests.
//
// Listens on the CANHub, verifies frames from the DUT, logs every milestone
// for twin.py, and responds:
//   - ID 0x100 (classic or 64-byte CAN FD): replies on ID 0x101 with payload
//     XOR 0x5A, preserving FDFormat and BitRateSwitch.
//   - ID 0x102 (filter probe): transmits three frames: standard 0x200 (should
//     be filtered out), extended 0x105 (should be filtered out), and standard
//     0x101 (should be accepted).
//   - ID 0x103 (load test): expects 4-byte LE sequence numbers 0..999 and
//     echoes each back on ID 0x101; logs `peer: load 1000` once all 1000 pass.
//   - ID 0x104 (bus-error trigger): holds the bus in error on the target
//     controller until it reaches Bus Off, then releases the bus so recovery
//     can succeed.
//

using System;
using System.Reflection;
using Antmicro.Renode.Core;
using Antmicro.Renode.Core.CAN;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Timers;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.CAN
{
    public class EmbrCanPeer : IDoubleWordPeripheral, IKnownSize, ICAN
    {
        public EmbrCanPeer(IMachine machine, IPeripheral faultTarget = null)
        {
            this.machine = machine;
            this.faultTarget = faultTarget;
            if(faultTarget != null)
            {
                var t = faultTarget.GetType();
                setBusErrorMethod = t.GetMethod("SetBusError", new[] { typeof(bool) });
                isBusOffProp = t.GetProperty("IsBusOff");
            }
            watchTimer = new LimitTimer(machine.ClockSource, 1000000, this, "busoff-watch",
                limit: 50, direction: Direction.Ascending, enabled: false, eventEnabled: true);
            watchTimer.LimitReached += OnWatchTick;
        }

        public long Size => 0x100;
        public event Action<CANMessageFrame> FrameSent;

        public uint ReadDoubleWord(long offset) => 0U;
        public void WriteDoubleWord(long offset, uint value) { }

        public void Reset()
        {
            watchTimer.Enabled = false;
            holdingBusError = false;
            sawBusOff = false;
            expectedSeq = 0;
            loadFramesOk = 0;
            echoCount = 0;
            fd64Count = 0;
        }

        public void OnFrameReceived(CANMessageFrame message)
        {
            if(message.ExtendedFormat)
            {
                return;
            }
            var id = message.StandardIdPart;
            var data = message.Data ?? Array.Empty<byte>();
            switch(id)
            {
            case IdEchoReq:
                HandleEcho(message, data);
                break;
            case IdFilterReq:
                HandleFilterProbe(data);
                break;
            case IdLoadReq:
                HandleLoad(data);
                break;
            case IdBusErrorReq:
                HandleBusErrorTrigger();
                break;
            }
        }

        private void HandleEcho(CANMessageFrame msg, byte[] data)
        {
            var reply = new byte[data.Length];
            for(var i = 0; i < data.Length; i++)
            {
                reply[i] = (byte)(data[i] ^ 0x5A);
            }
            echoCount++;
            if(msg.FDFormat && msg.BitRateSwitch && data.Length == 64)
            {
                fd64Count++;
                this.Log(LogLevel.Info, "peer: fd64 ok ({0})", fd64Count);
            }
            else if(sawBusOff)
            {
                this.Log(LogLevel.Info, "peer: post-recovery ok");
            }
            else
            {
                this.Log(LogLevel.Info, "peer: echo ok ({0})", echoCount);
            }
            FrameSent?.Invoke(new CANMessageFrame(IdReply, reply, false, false, msg.FDFormat, msg.BitRateSwitch));
        }

        private void HandleFilterProbe(byte[] data)
        {
            this.Log(LogLevel.Info, "peer: filter probe");
            // 1) Non-matching standard ID (must be rejected by DUT filter).
            FrameSent?.Invoke(new CANMessageFrame(0x200U, new byte[] { 0xDE, 0xAD }, false, false, false, false));
            // 2) Extended frame (must be rejected by DUT standard filter).
            FrameSent?.Invoke(CANMessageFrame.CreateWithExtendedId(0x105U, new byte[] { 0xBE, 0xEF }, true, false, false, false));
            // 3) Matching standard ID 0x101 (must be accepted by DUT).
            var tag = data.Length >= 2 ? new byte[] { data[0], data[1], 0xF1, 0x7E } : new byte[] { 0xF1, 0x7E };
            FrameSent?.Invoke(new CANMessageFrame(IdReply, tag, false, false, false, false));
        }

        private void HandleLoad(byte[] data)
        {
            if(data.Length < 4)
            {
                this.Log(LogLevel.Error, "peer: load frame too short ({0})", data.Length);
                return;
            }
            var seq = (uint)(data[0] | (data[1] << 8) | (data[2] << 16) | (data[3] << 24));
            if(seq == expectedSeq)
            {
                expectedSeq++;
                loadFramesOk++;
                if(loadFramesOk == 1000)
                {
                    this.Log(LogLevel.Info, "peer: load 1000 ok");
                }
            }
            else
            {
                this.Log(LogLevel.Error, "peer: load seq mismatch got {0} want {1}", seq, expectedSeq);
            }
            var reply = new byte[data.Length];
            Array.Copy(data, reply, data.Length);
            reply[4 % reply.Length] ^= 0x33;
            FrameSent?.Invoke(new CANMessageFrame(IdReply, reply, false, false, false, false));
        }

        private void HandleBusErrorTrigger()
        {
            if(setBusErrorMethod == null || isBusOffProp == null)
            {
                this.Log(LogLevel.Error, "peer: no faultTarget wired for bus error");
                return;
            }
            this.Log(LogLevel.Info, "peer: bus-error held");
            holdingBusError = true;
            setBusErrorMethod.Invoke(faultTarget, new object[] { true });
            watchTimer.Enabled = true;
            // Acknowledge to the DUT that the bus is now held in dominant error.
            FrameSent?.Invoke(new CANMessageFrame(IdReply, new byte[] { 0xE4, 0x01 }, false, false, false, false));
        }

        private void OnWatchTick()
        {
            if(!holdingBusError || isBusOffProp == null)
            {
                watchTimer.Enabled = false;
                return;
            }
            var bo = (bool)isBusOffProp.GetValue(faultTarget);
            if(bo)
            {
                // Release the bus once the DUT has entered Bus Off so recover() can succeed.
                holdingBusError = false;
                sawBusOff = true;
                setBusErrorMethod.Invoke(faultTarget, new object[] { false });
                watchTimer.Enabled = false;
                this.Log(LogLevel.Info, "peer: bus-error released after bus-off");
            }
        }

        private const uint IdEchoReq = 0x100U;
        private const uint IdReply = 0x101U;
        private const uint IdFilterReq = 0x102U;
        private const uint IdLoadReq = 0x103U;
        private const uint IdBusErrorReq = 0x104U;

        private readonly IMachine machine;
        private readonly IPeripheral faultTarget;
        private readonly MethodInfo setBusErrorMethod;
        private readonly PropertyInfo isBusOffProp;
        private readonly LimitTimer watchTimer;

        private bool holdingBusError;
        private bool sawBusOff;
        private uint expectedSeq;
        private uint loadFramesOk;
        private uint echoCount;
        private uint fd64Count;
    }
}
