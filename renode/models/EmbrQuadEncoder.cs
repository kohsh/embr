//
// EmbrQuadEncoder.cs - A quadrature rotary encoder with a push switch.
//
// GPIO outputs: 0 = A, 1 = B (Gray code, four steps a detent), 2 = the
// switch (active low by default: idle high, as with the MCU's pull-up).
// Renode's STM32 timers don't count A/B edges in encoder mode, so a turn
// also adds four counts a detent to the timer's CNT at $counterAddress
// (0 for none). A held switch stays held through a reset, so a bootloader
// can read it as it starts.
//
// Driven from the monitor (Turn, SetPressed, Pulse) or by EmbrPanelBridge.cs.
// Register it with `@ none` and wire its outputs in the platform file.
//
using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class EmbrQuadEncoder : INumberedGPIOOutput, IPeripheral
    {
        public const int OutA = 0;
        public const int OutB = 1;
        public const int OutSwitch = 2;

        private static readonly bool[,] QuadTable = new bool[4, 2]
        {
            { false, false },
            { true,  false },
            { true,  true  },
            { false, true  }
        };

        private readonly IMachine machine;
        private readonly ulong counterAddress;
        private readonly bool switchActiveLow;
        private int phase;
        private volatile bool pressed;

        public IReadOnlyDictionary<int, IGPIO> Connections { get; }

        public EmbrQuadEncoder(IMachine machine, ulong counterAddress = 0, bool switchActiveLow = true)
        {
            this.machine = machine;
            this.counterAddress = counterAddress;
            this.switchActiveLow = switchActiveLow;
            Connections = new Dictionary<int, IGPIO>
            {
                [OutA] = new GPIO(),
                [OutB] = new GPIO(),
                [OutSwitch] = new GPIO(),
            };
            DriveSwitch();
        }

        public bool Pressed => pressed;

        public void Reset()
        {
            DriveSwitch();
        }

        /// Turns @p detents detents (positive: clockwise).
        public void Turn(int detents)
        {
            if (detents == 0)
            {
                return;
            }
            machine.LocalTimeSource.ExecuteInNearestSyncedState(_ =>
            {
                if (counterAddress != 0)
                {
                    try
                    {
                        uint cnt = machine.SystemBus.ReadDoubleWord(counterAddress);
                        machine.SystemBus.WriteDoubleWord(counterAddress, (uint)((cnt + (uint)(detents * 4)) & 0xFFFFU));
                    }
                    catch (Exception ex)
                    {
                        this.Log(LogLevel.Warning, "Failed to update the timer's CNT: {0}", ex.Message);
                    }
                }
                int dir = detents > 0 ? 1 : -1;
                for (int i = 0; i < Math.Abs(detents) * 4; ++i)
                {
                    phase = (phase + dir + 4) & 3;
                    Connections[OutA].Set(QuadTable[phase, 0]);
                    Connections[OutB].Set(QuadTable[phase, 1]);
                }
            });
        }

        /// Holds the switch down (true) or lets it go.
        public void SetPressed(bool down)
        {
            pressed = down;
            machine.LocalTimeSource.ExecuteInNearestSyncedState(_ => DriveSwitch());
        }

        /// Presses the switch for @p durationMs of virtual time (at least 10).
        public void Pulse(int durationMs)
        {
            durationMs = Math.Max(durationMs, 10);
            machine.LocalTimeSource.ExecuteInNearestSyncedState(_ =>
            {
                Connections[OutSwitch].Set(!switchActiveLow);
                machine.ScheduleAction(TimeInterval.FromMilliseconds((ulong)durationMs), __ => DriveSwitch());
            });
        }

        /// Drives the switch output from the held state again (after the
        /// platform's GPIO connections are made).
        public void Sync()
        {
            machine.LocalTimeSource.ExecuteInNearestSyncedState(_ => DriveSwitch());
        }

        private void DriveSwitch()
        {
            Connections[OutSwitch].Set(pressed != switchActiveLow);
        }
    }
}
