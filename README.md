# Bok OS

![Bok OS](docs/images/hero.jpg)

A from-scratch, bare-metal operating system for the [Flipper Zero](https://flipperzero.one)
(STM32WB55RG). No FreeRTOS, no vendored HAL app logic — own boot code, own scheduler, own
drivers, written against the datasheets and the STM32WB55 reference manual (RM0434).

This is a hobby/learning OS project, not a firmware "mod." It does not use or depend on
Flipper's official `flipperzero-firmware` source beyond reading it as a reference for pin
mappings and sanity-checking register use.

## Status

**Install it from a browser at [bok-os.com](https://bok-os.com/#install)** (Chrome or Edge), or
build it yourself as below.

Milestones 0-4 (clock, GPIO, display, preemptive scheduler, SD + FatFs) are confirmed on real
hardware, as are first slices of the CC1101, IR and NFC drivers. Milestone 7 (2027-01-01)
rebuilt the GUI and added the backlight, battery, clock, sound, infrared learn/replay, games
and crash recovery. Milestone 8 added card IDs, remote recognition, infrared buttons grouped by
device, a hen that levels up, a lock screen, USB access and the web installer. It runs on a real
Flipper; the individual hardware features still need confirming one by one. See [`docs/ROADMAP.md`](docs/ROADMAP.md) for details and
[`docs/HARDWARE.md`](docs/HARDWARE.md) for the chip notes.

## Hard constraints (read before touching the linker script or startup code)

1. **BLE is out of scope for v1.** The Cortex-M0+ radio core runs ST's closed-source
   wireless stack. Talking to it means implementing their IPCC/mailbox protocol correctly
   or you corrupt shared state. Not attempted until the rest of the OS is solid.
2. **Never touch SRAM2a/SRAM2b (`0x20030000`–`0x2003FFFF`).** Part of it is hardware-secured
   for CPU2-only access; part is the IPCC shared-memory region. Bok OS's linker script only
   ever claims SRAM1 (`0x20000000`, 192 KB).
3. **Leave flash headroom.** Confirmed on real hardware: the device's own option bytes
   (`SFSA=0xD7`) put the secure/non-secure flash boundary at `0x080D7000` (880,640 bytes
   in) — the wireless-stack region past that is walled off from non-secure code by
   hardware, independent of RDP level. Bok OS's 512 KB flash claim stays well inside that,
   on purpose — no reason to push closer to a boundary enforced by the silicon itself.
4. **Back up the stock firmware before flashing anything.** Full flash dump every time,
   before this touches real hardware — via USB DFU (`make backup`, no extra hardware
   needed) or SWD/OpenOCD, see `docs/TOOLCHAIN.md` for both. Do this before milestone 1.

## Toolchain

```
# Linux
sudo apt install -y gcc-arm-none-eabi dfu-util
# macOS
brew install arm-none-eabi-gcc dfu-util
```

See [`docs/TOOLCHAIN.md`](docs/TOOLCHAIN.md) for CMSIS vendoring and flashing/debugging setup.

## Everyday commands

```
make                build it
make test           check the decoders, the USB commands and the backup checker on this computer
make sim            run the interface on this computer
make check-backup   is the saved original firmware complete?
make restore        put the original firmware back, and prove it arrived
tools/bok.py        files, log, screenshots and updates over USB, while Bok OS runs (--help)
```

## Layout

```
boot/       vector table + reset handler + early clock bring-up
kernel/     scheduler, drivers, the UI framework (canvas.c, text.c, ui.c) and the apps
            (app_*.c). The Makefile lists which files touch hardware (DRIVERS_C) and
            which don't (UI_C)
include/    shared headers
tools/      bok.py: talks to a running Flipper over USB; test/: checks; sim/: runs the real UI code on a computer (make sim); openocd/: config for
            the optional SWD probe
site/       the website: a static page. `make web` rebuilds its playable Flipper from
            UI_C (tools/web), `make webfont` its lettering, and `make release` the firmware
            that its installer (install.js) puts on a Flipper
docs/       hardware notes, roadmap, toolchain setup
```

## License

MIT — see [`LICENSE`](LICENSE).
