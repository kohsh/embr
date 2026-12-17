# Embr Link Serial

**Component** (C++20, host). Serial ports for host programs:

- `enumerateSerialPorts()`: every serial port with its USB vendor and
  product IDs and strings (IOKit on macOS, SetupAPI on Windows, sysfs on
  Linux).
- `scoreSerialPort()`, `findBestSerialPort()`, `detectSerialPort()`: pick a
  product's port by its USB identity (`SerialMatchCriteria`: manufacturer,
  product and serial number prefix), never by VID/PID, which belong to the
  chip vendor.
- `SerialPortWatcher`: reports matching ports as they appear and go, so a
  host can serve every connected device.
- `SerialTransport`: an `embr::link::ITransport` over a serial port or
  pseudo-terminal, optionally reopening it after an unplug.
- `touchSerialPort()`: the 1200-baud touch that asks a running app to
  restart into its bootloader.

The transport and the touch claim the port for their process (an advisory
lock every Embr host takes, and `TIOCEXCL`; Windows ports are exclusive
already), so two host programs never talk to one device at once.

Used by [Embr Boot Update](../../boot/update/README.md) and
[Embr Boot Tool](../../boot/tool/README.md).

API: [`embr_link_serial`](https://kohsh.github.io/embr/group__embr__link__serial.html).
