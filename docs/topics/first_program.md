# Your First Program

From nothing to a program of your own on a board, or without one on your computer. It takes
about a quarter of an hour, and most of that is downloads.

## 1. Copy the starter project

```sh
git clone --depth 1 https://github.com/kohsh/embr.git
cp -R embr/template my_product
cd my_product
```

You need nothing else of what you have cloned: the project fetches Embr by itself.

## 2. Run it on your computer

```sh
cmake --preset computer
cmake --build --preset computer
./build/computer/my_product
```

`hello`, and then one line a second: `9: average 24 degrees`. Three tasks are running, as threads.
The program doesn't know that it isn't on a chip.

## 3. Change something

Open `src/app.c`. This is one of its tasks:

```c
static void
blink(void *pArg)
{
    (void)pArg;
    for (bool bOn = true;; bOn = !bOn)
    {
        boardLed(bOn);
        (void)embrOsSleepMs(BLINK_EVERY_MS);
    }
}
```

A task is a function, with a stack and an object, which are variables above it:

```c
static embrOsTaskObj_t s_blink;
EMBR_OS_STACK(s_blinkStack, STACK_BYTES);
```

and `appStart()` starts it. Add a fourth in the same way, which prints something every three
seconds with `boardPrint()`, and build again.

**If it doesn't start,** `appStart()` says so and stops: most often a stack that is too small, or a
task without its `embrOsTaskConfig_t::entry`.

## 4. Put it on a board

The project's [README](../../template/README.md#put-it-on-a-board) has a table: the preset for your
board, what to install, and how to write the program to it. The program is the same.

## 5. Put your own thing in

- `measure()` hands its readings to `report()` through a **queue**. That is the usual way to pass
  data from one task to another, or from an interrupt to a task.
- `readSensor()` is where a real one goes: pins, I2C, SPI and the rest are in
  [the HAL](../../src/hal/README.md), with [an example for each](../../examples/README.md).
- For anything else that tasks need of each other:
  [which part for which job](../../src/os/README.md).

You know another RTOS already? [The calls side by side](os_from_others.md).
