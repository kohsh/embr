# Embr Test Support

**Component** (C++20, host). Helpers for unit tests of serial and network
code:

- `TestSocket`: a blocking loopback TCP socket for mock peers.
- `PseudoTerminal`: a raw pseudo-terminal pair standing in for a serial
  device (Linux and macOS; on Windows `isSupported()` is false and tests skip).

API: [`embr_sim_test_support`](https://kohsh.github.io/embr/group__embr__sim__test__support.html).
