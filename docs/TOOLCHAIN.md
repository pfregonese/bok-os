# Toolchain setup

## Gotcha: power-cycle fully every so often during a long flash/test session

Confirmed the hard way (2026-12-30): after many consecutive DFU reflashes without ever
fully power-cycling the device, a previously-confirmed-working build started buzzing the
vibration motor nonstop, immediately, with zero pattern. Re-flashing the *exact same*
binary that had already worked perfectly reproduced it identically — ruling out a code
bug. A full power cycle (unplug USB, hold BACK alone for 30s per the "Hardware Power
Reset" combo in Flipper's own `documentation/KeyCombo.md`, then replug) fixed it
immediately; the same proven-good binary went straight back to working correctly.

Takeaway: `dfu-util`'s `:leave` only does a CPU-level reset, not a true power-on reset.
Something analog (most likely in the motor driver circuit, possibly a GPIO-adjacent latch)
can apparently accumulate a bad state across many soft resets that only a real power cycle
clears. If something that was previously working suddenly isn't, and the firmware hasn't
meaningfully changed, try a full power cycle before assuming it's a code regression.

## Install

```
sudo apt install -y gcc-arm-none-eabi gdb-multiarch openocd cmake
```

macOS: `brew install arm-none-eabi-gcc dfu-util`. Homebrew's compiler has no C library, which
is fine: `include/string.h` declares the few functions Bok OS implements itself.

Verify:

```
arm-none-eabi-gcc --version
openocd --version
```

## Vendored dependencies

Three git submodules — see docs/HARDWARE.md for why and what we do/don't take from each:

```
git submodule update --init --recursive
```

- `vendor/cmsis-wb` — `STMicroelectronics/cmsis_device_wb` (BSD-3-Clause). Bok OS uses only
  `Include/stm32wb55xx.h` (register/bitfield definitions).
- `vendor/cmsis-core` — `ARM-software/CMSIS_6` (Apache-2.0). Bok OS uses only
  `CMSIS/Core/Include/core_cm4.h` and its supporting headers (`cmsis_compiler.h`,
  `cmsis_gcc.h`, `cmsis_version.h`) — the generic Cortex-M4 intrinsics/types that
  `stm32wb55xx.h` itself depends on.
- `vendor/fatfs` — `STMicroelectronics/stm32-mw-fatfs` (BSD-3-Clause, the same FatFs
  distribution the official firmware itself uses). Bok OS uses `source/ff.c`/`ff.h`
  unmodified, plus `source/ffunicode.c` unmodified too — needed once `include/ffconf.h`
  turned `FF_FS_EXFAT`/`FF_USE_LFN` on (Milestone 4's real fix for a card formatted
  exFAT, not the FAT32 the original config assumed; LFN is **on**, not off, as an
  earlier pass of this doc said before that fix shipped). `kernel/diskio.c` (our own
  glue to `kernel/sdcard.c`) and `include/ffconf.h` (our own configuration) are
  original. `ff_gen_drv.c`'s multi-driver registration wrapper and `ffsystem*.c` still
  aren't used — Bok OS has exactly one physical drive and doesn't need FatFs's own
  thread-safety wrappers (there's exactly one task that ever touches the filesystem).
  Compiled under its own, more lenient warning flags
  (`VENDOR_CFLAGS` in the Makefile) — third-party code is held to its own project's
  standards, not Bok OS's `-Wall -Wextra -Werror`.

None of the three submodules' startup files, linker scripts, or HAL/app-layer source are
used — those are reimplemented from scratch (`boot/`, `kernel/`).

## Build

```
make
```

Produces `build/bokos.elf`, `build/bokos.bin`, `build/bokos.hex`, and prints a `size` report.

## Looking at the UI without the device

`make sim` builds the real UI and app code for this computer with pretend hardware. Feed it a
script (commands are listed at the top of `tools/sim/sim.c`) and it saves frames as images:

```
printf 'wait 1000\npress ok\nwait 500\nshot menu\n' | build/sim /tmp
echo 'mash 15000 1' | build/sim /tmp     # random input, with address/UB sanitizers on
```

It can't check timing, drivers or anything electrical.

`make test` checks the radio decoders with jittery made-up signals, the card reading with pretend
cards, old settings files, the backup checker, and `tools/bok.py` against the simulator through a
pretend serial port. `tools/test/installer.js` runs the website's installer in Chrome against a
pretend bootloader; its first lines say how to run it.

## Talking to it over USB

While Bok OS runs, it appears as a serial port. `tools/bok.py` finds it (macOS and Linux, nothing
to install):

```
tools/bok.py info
tools/bok.py log
tools/bok.py card             # file system, free space, errors
tools/bok.py power            # charger and battery registers
tools/bok.py get music/song.txt
tools/bok.py put song.txt music/
tools/bok.py screen picture.png
tools/bok.py flash            # restarts into update mode, installs build/bokos.bin
```

Any serial terminal works too: type `help`. While the lock screen is up, everything except `help`
and `info` is refused.

## Flashing: two paths, no hardware purchase required for either

### Path A — USB DFU (no probe needed)

The STM32WB55 has a ROM-resident USB DFU bootloader, separate from both Flipper's own
bootloader and from user flash — it's reachable over the same USB-C cable already on the
device. Confirmed from Flipper's own `documentation/KeyCombo.md`: holding **OK** at reset
forces the chip straight into this ROM bootloader ("Hardware DFU"), bypassing Flipper's
signed bootloader entirely. Also confirmed from the official firmware's own option-bytes
config (`scripts/ob.data`: `RDP:0xAA`, i.e. readout protection **Level 0**) that flash
reads aren't blocked — so the backup step below works via DFU too, not just SWD.

Install:
```
sudo apt install -y dfu-util
```

Easiest way into DFU mode once Bok OS runs: Settings > Update mode, or hold LEFT while it
starts. If neither works, use the hardware combo below.

Enter DFU mode (per Flipper's docs, the "Hardware Reset + Hardware DFU" combo — works even
if Flipper's own bootloader is damaged, since it never touches it):
```
Press and hold LEFT + BACK + OK together for a couple of seconds, then release BACK and LEFT.
```
Confirm it enumerates:
```
dfu-util -l
# should list "Found DFU: [0483:df11] ... STM32  BOOTLOADER ..."
```

**Step 0, always, before flashing anything custom** — dump stock firmware, put it somewhere
outside this repo (`make backup` does this, or run it directly):
```
mkdir -p backups
dfu-util -a 0 -s 0x08000000:880640 -U backups/stock_firmware.bin
```
That is everything up to `0x080D7000`. The Bluetooth core's area after it can't be read, and
trying to makes the dump fail (see `HARDWARE.md`).
`make check-backup` says whether a dump is complete and could start. To go back to the original:
```
make restore                          # or: make restore BACKUP=path/to/file.bin
```
It writes the dump, reads it all back and compares every byte. Without a dump, use Repair in the
official qFlipper app while the Flipper is in DFU mode.

Flash Bok OS (`make flash`, or directly):
```
dfu-util -a 0 -s 0x08000000:leave -D build/bokos.bin
```
`:leave` tells the bootloader to reset and run the new firmware immediately.

**What DFU can't do:** breakpoints, single-stepping, live register/memory inspection while
running. It's flash-and-reset only. Fine for "did Milestone 1 actually boot" — not enough
if something hangs inside `clock_init()` and you need to see why.

### Path B — SWD probe (optional, for real debugging)

An ST-Link V2/V3 (genuine or clone) wired to the Flipper Zero's SWD debug header. OpenOCD
config is at `tools/openocd/flipper.cfg`. Install `openocd` and `gdb-multiarch` (already in
the main install command above).

Backup:
```
mkdir -p backups
openocd -f tools/openocd/flipper.cfg -c "init; reset halt; \
  dump_image backups/stock_firmware.bin 0x08000000 0xD7000; shutdown"
```

Flash:
```
openocd -f tools/openocd/flipper.cfg -c "program build/bokos.elf verify reset exit"
```

Interactive debug:
```
# terminal 1
openocd -f tools/openocd/flipper.cfg

# terminal 2
gdb-multiarch build/bokos.elf -ex "target extended-remote :3333"
```
