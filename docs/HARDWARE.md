# Hardware notes

Target: Flipper Zero, MCU is an **STM32WB55RG** (dual-core: Cortex-M4 application core +
Cortex-M0+ radio core running ST's closed-source BLE/802.15.4 stack).

Everything below marked with a source link was pulled from ST's actual reference manual
(RM0434) or datasheet, not from memory — verify against the PDF directly before relying on
it for anything that writes to flash.

## Memory map (confirmed against RM0434 / DS11929)

| Region  | Base         | Size   | Notes |
|---------|--------------|--------|-------|
| Flash   | `0x08000000` | 1 MB   | Shared between CPU1 app and CPU2 wireless stack. **Confirmed on real hardware** (2026-12-30, via a DFU read of the device's own option bytes): `SFSA=0xD7` puts the secure/non-secure boundary at `0x080D7000` (880,640 bytes in) — flash past that point is hardware-walled off from non-secure code, enforced independent of RDP level. Attempting to read past it over DFU hard-faults the bootloader (confirmed empirically: two attempts to dump the full 1MB both failed at exactly this offset and reset the device). Bok OS's 512 KB claim stays well clear of it. |
| SRAM1   | `0x20000000` | 192 KB | CPU1 general-purpose RAM. This is what Bok OS's linker script claims. |
| SRAM2a  | `0x20030000` | 32 KB  | Mirrored at `0x10000000`. Hardware parity check. Partly secured for CPU2-only access. |
| SRAM2b  | `0x20038000` | 32 KB  | Contiguous with SRAM2a, mirrored at `0x10008000`. Carries the IPCC shared-memory mailbox used for CPU1↔CPU2 communication. |

Total SRAM: 256 KB. **Bok OS v1 does not touch SRAM2a/SRAM2b at all.**

Sources:
- [STM32WB55xx Reference Manual (RM0434)](https://www.st.com/resource/en/reference_manual/rm0434-multiprotocol-wireless-32bit-mcu-armbased-cortexm4-with-fpu-bluetooth-lowenergy-and-802154-radio-solution-stmicroelectronics.pdf)
- [STM32WB55RG Datasheet (DS11929)](https://www.st.com/resource/en/datasheet/stm32wb55rg.pdf)

## Peripherals (by driver milestone — see ROADMAP.md)

| Function     | Chip        | Bus | Notes |
|--------------|-------------|-----|-------|
| Display      | ST7567, 128x64, 1.4" | SPI2 ("bus D") | Confirmed. |
| Sub-GHz      | CC1101      | SPI1 ("bus R") | TI chip, fully public datasheet, realistic to drive from scratch. On its own bus, separate from display/NFC/SD. |
| NFC          | ST25R3916   | SPI2 ("bus D") | Public datasheet exists but the ISO14443 stack on top of it is the hardest driver in this project. |
| SD card      | —           | SPI2 ("bus D") | SD SPI-mode command set is public and simple relative to SDIO. |
| IR           | LED + photodiode | GPIO/timer | TX via timer PWM, RX via input capture. |
| Radio (BLE)  | CPU2 (M0+) + ST closed-source stack | IPCC | Deferred — see ROADMAP.md non-goals/stretch section. |

### Pin map (confirmed against the official `flipperzero-firmware` source, read only as a
pin-mapping reference — see README.md for what that boundary means)

| Signal | Port/Pin | Source |
|---|---|---|
| HSE crystal | 32 MHz | drives SYSCLK directly on reset; Bok OS runs it through the PLL to 64MHz (`docs/ROADMAP.md`, `kernel/clock.c`) |
| Display CS | PC11 | `furi_hal_resources.h` |
| Display DC/DI | PB1 | `furi_hal_resources.h` |
| Display RESET | PB0 | `furi_hal_resources.h` |
| CC1101 (Sub-GHz) CS | PD0 | `furi_hal_resources.h` |
| NFC (ST25R3916) CS | PE4 | `furi_hal_resources.h` |
| SD card CS | PC12 | `furi_hal_resources.h` |
| SPI "bus R" (radio) SCK/MISO/MOSI | PA5 / PB4 / PB5 | on **SPI1**, **AF5** (`furi_hal_spi_config.c`) |
| SPI "bus D" (display/NFC/SD) SCK/MISO/MOSI | PD1 / PC2 / PB15 | on **SPI2**, **AF5** (`furi_hal_spi_config.c`) |
| Debug UART TX/RX | PB6 / PB7 | **USART1**, **AF7** (`furi_hal_resources.h`, `furi_hal_serial.c`) |
| LPUART1 (lower-power alt., unused by Bok OS v1) | — | **AF8** (`furi_hal_serial.c`) |
| IR RX / TX | PA0 / PB9 | `furi_hal_resources.h` |
| Vibro motor | PA8 | `furi_hal_resources.h` — this is what `kernel/main.c`'s Milestone 1 blinky toggles |
| Button Up/Down/Left/Right/OK/Back | PB10 / PC6 / PB11 / PB12 / PH3 / PC13 | `furi_hal_resources.h` |

All of the above were read directly out of the official firmware's source (not inferred, not
typed from memory) — specifically `targets/f7/furi_hal/furi_hal_resources.h`,
`furi_hal_spi_config.c`, and `furi_hal_serial.c` in `flipperdevices/flipperzero-firmware`.
That's exactly the kind of reference use the README's "not a reskinned fork" boundary
allows: pin mappings and AF numbers are a fact about the board, not driver logic. The
notification LED and display backlight are driven through an LP5562 I2C LED driver chip,
not a plain GPIO — more involved than Milestone 1 needs, deferred to whenever Bok OS gets
an I2C driver.

## CMSIS vendoring

Bok OS writes its own startup code and drivers, but re-deriving every peripheral register
offset from the reference manual by hand is just a source of typos. Two packages are
vendored as git submodules, register/bitfield definitions only — no startup files, no HAL
app logic from either:

- `vendor/cmsis-wb/` — ST's STM32WB55 device headers (`STMicroelectronics/cmsis_device_wb`,
  BSD-3-Clause). Gives us `stm32wb55xx.h` (every peripheral's register layout and bitfields).
- `vendor/cmsis-core/` — ARM's own generic Cortex-M4 core headers
  (`ARM-software/CMSIS_6`, Apache-2.0). `stm32wb55xx.h` depends on this directly
  (`core_cm4.h`) — it's ARM's own repo, not ST's redistribution of it, since that's the more
  correct upstream to vendor from.

See `docs/TOOLCHAIN.md` for the `git submodule update --init` command.
