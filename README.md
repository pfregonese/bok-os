# Bok OS

A from-scratch, bare-metal operating system for the [Flipper Zero](https://flipperzero.one)
(STM32WB55RG). No FreeRTOS, no vendored HAL app logic — own boot code, own scheduler, own
drivers, written against the datasheets and the STM32WB55 reference manual (RM0434).

This is a hobby/learning OS project, not a firmware "mod." It does not use or depend on
Flipper's official `flipperzero-firmware` source beyond reading it as a reference for pin
mappings and sanity-checking register use.

## Status

Pre-bring-up. See [`docs/ROADMAP.md`](docs/ROADMAP.md) for the milestone plan and
[`docs/HARDWARE.md`](docs/HARDWARE.md) for the chip/memory-map notes this project is built
against.

## Hard constraints (read before touching the linker script or startup code)

1. **BLE is out of scope for v1.** The Cortex-M0+ radio core runs ST's closed-source
   wireless stack. Talking to it means implementing their IPCC/mailbox protocol correctly
   or you corrupt shared state. Not attempted until the rest of the OS is solid.
2. **Never touch SRAM2a/SRAM2b (`0x20030000`–`0x2003FFFF`).** Part of it is hardware-secured
   for CPU2-only access; part is the IPCC shared-memory region. Bok OS's linker script only
   ever claims SRAM1 (`0x20000000`, 192 KB).
3. **Leave flash headroom.** The wireless stack binary lives somewhere near the top of the
   1 MB flash on a real device, with the exact boundary depending on which FUS/stack version
   is installed. Until a target device's actual layout is dumped and confirmed, Bok OS claims
   only the first 512 KB of flash for CPU1 code.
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
kernel/     scheduler, memory allocator, IPC, core OS
drivers/    one subdir per peripheral (display, subghz, nfc, sd, ir, usb, gpio)
include/    shared headers
tools/      OpenOCD configs, flashing/debug helper scripts
docs/       hardware notes, roadmap, toolchain setup
```

## License

MIT — see [`LICENSE`](LICENSE).
