# Bok OS

![Bok OS](docs/images/hero.jpg)

A from-scratch, bare-metal operating system for the [Flipper Zero](https://flipperzero.one)
(STM32WB55RG). No FreeRTOS, no vendored HAL app logic — own boot code, own scheduler, own
drivers, written against the datasheets and the STM32WB55 reference manual (RM0434).

This is a hobby/learning OS project, not a firmware "mod." It does not use or depend on
Flipper's official `flipperzero-firmware` source beyond reading it as a reference for pin
mappings and sanity-checking register use.

## Status

Milestones 0-4 (clock/GPIO/SysTick, buttons/UART/display/font, preemptive scheduler,
SD + FatFs storage) are confirmed on real hardware. Milestone 5 (CC1101 Sub-GHz, IR,
ST25R3916 NFC) has each driver's first real hardware-confirmed slice in; USB device mode
hasn't started. Milestone 6 (a real GUI — menu, icons, screen navigation, six live app
screens, animated boot) is built and awaiting its first real-hardware confirmation. See
[`docs/ROADMAP.md`](docs/ROADMAP.md) for the full milestone-by-milestone detail and
[`docs/HARDWARE.md`](docs/HARDWARE.md) for the chip/memory-map notes this project is built
against.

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
sudo apt install -y gcc-arm-none-eabi gdb-multiarch openocd cmake
```

See [`docs/TOOLCHAIN.md`](docs/TOOLCHAIN.md) for CMSIS vendoring and flashing/debugging setup.

## Layout

```
boot/       vector table + reset handler + early clock bring-up
kernel/     scheduler, memory allocator, every driver (display, SPI, SD/FatFs, CC1101,
            IR, NFC), and the GUI (menu widget, screen stack, app screens) -- the
            original plan split drivers into their own top-level directory, but one
            flat kernel/ ended up simpler in practice for a project this size
include/    shared headers
tools/      OpenOCD config for the optional SWD-probe debugging path (docs/TOOLCHAIN.md)
            -- not needed to build/flash Bok OS at all, that's all done via USB DFU
docs/       hardware notes, roadmap, toolchain setup
```

## License

MIT — see [`LICENSE`](LICENSE).
