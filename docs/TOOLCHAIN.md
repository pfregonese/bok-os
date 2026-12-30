# Toolchain setup

## Install

```
sudo apt install -y gcc-arm-none-eabi gdb-multiarch openocd cmake
```

Verify:

```
arm-none-eabi-gcc --version
openocd --version
```

## CMSIS register headers

Vendored as a git submodule (register definitions only — see docs/HARDWARE.md for why
and what we do/don't take from it):

```
git submodule update --init vendor/cmsis-wb
```

This pulls `STMicroelectronics/cmsis_device_wb`, BSD-3-Clause licensed. Bok OS uses only
`vendor/cmsis-wb/Include/stm32wb55xx.h` (register/bitfield definitions) for driver work from
Milestone 2 onward. It does not use that package's startup files, linker scripts, or any
HAL/app-layer source — those are reimplemented from scratch (`boot/`, `kernel/`).

## Build

```
make
```

Produces `build/bokos.elf`, `build/bokos.bin`, `build/bokos.hex`, and prints a `size` report.

## Debug probe

An ST-Link V2/V3 (genuine or clone) wired to the Flipper Zero's SWD debug header. OpenOCD
config is at `tools/openocd/flipper.cfg`.

### Step 0, always, before flashing anything custom

Dump the stock firmware and put the dump somewhere outside this repo:

```
mkdir -p backups
openocd -f tools/openocd/flipper.cfg -c "init; reset halt; \
  dump_image backups/stock_firmware.bin 0x08000000 0x100000; shutdown"
```

Confirm you can restore it (reflash the dump, confirm the stock OS boots normally) before
ever flashing Bok OS to the same device.

### Flash Bok OS

```
openocd -f tools/openocd/flipper.cfg -c "program build/bokos.elf verify reset exit"
```

### Interactive debug

```
# terminal 1
openocd -f tools/openocd/flipper.cfg

# terminal 2
gdb-multiarch build/bokos.elf -ex "target extended-remote :3333"
```
