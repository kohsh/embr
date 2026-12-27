# OS Backend: A Computer

**Backend** (C++20, host; `embr::os_host`). The [OS interface](../README.md) on the C++
standard library: each task is a thread. A program written for a chip runs on a computer,
with its debugger and sanitizers, and without an emulator.

All tasks run at once, so a priority only decides who is first in line. A program that
relies on a higher priority to keep others out has a fault that shows here.

`<embr/os/host.h>` has what a test needs beside:

| Call | What for |
| :-- | :-- |
| `embrOsHostClockTakeOver()`, `embrOsHostClockAdvance()` | Time stands still until the test moves it: a timeout of an hour takes no time |
| `embrOsHostOnWait()` | Something to do when a thread is about to wait, as an interrupt would: tests of drivers need no second thread |
| `embrOsHostInterruptBegin()`, `embrOsHostInterruptEnd()` | This thread plays an interrupt |
| `embrOsHostSetRunning()` | What a program does before the kernel runs |
| `embrOsHostWaiting()` | How many threads wait right now |

API: [`embr_os`](https://kohsh.github.io/embr/group__embr__os.html).
