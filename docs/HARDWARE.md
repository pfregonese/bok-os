# Hardware notes

Target: Flipper Zero, MCU is an **STM32WB55RG** (dual-core: Cortex-M4 application core +
Cortex-M0+ radio core running ST's closed-source BLE/802.15.4 stack).

Everything below marked with a source link was pulled from ST's actual reference manual
(RM0434) or datasheet, not from memory — verify against the PDF directly before relying on
it for anything that writes to flash.

## Memory map (confirmed against RM0434 / DS11929)

| Region  | Base         | Size   | Notes |
|---------|--------------|--------|-------|
| Flash   | `0x08000000` | 1 MB   | Shared between CPU1 app and CPU2 wireless stack. Exact split depends on installed FUS/stack version — **do not assume the full 1 MB is yours.** |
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
| Display      | SPI LCD     | SPI | Controller part number to be confirmed against the actual board/schematic before writing the init sequence — do not assume from memory. |
| Sub-GHz      | CC1101      | SPI | TI chip, fully public datasheet, realistic to drive from scratch. |
| NFC          | ST25R3916   | SPI | Public datasheet exists but the ISO14443 stack on top of it is the hardest driver in this project. |
| SD card      | —           | SPI | SD SPI-mode command set is public and simple relative to SDIO. |
| IR           | LED + photodiode | GPIO/timer | TX via timer PWM, RX via input capture. |
| Radio (BLE)  | CPU2 (M0+) + ST closed-source stack | IPCC | Deferred — see ROADMAP.md non-goals/stretch section. |

**Action item before milestone 2:** pull up the actual Flipper Zero schematic (publicly
released by Flipper Devices) to confirm which GPIOs map to which chip-select/data/clock
lines, and confirm the display controller part number, before writing any driver code
against assumed pin numbers.

## CMSIS vendoring

Bok OS writes its own startup code and drivers, but re-deriving every peripheral register
offset from the reference manual by hand is just a source of typos. Plan is to vendor ST's
CMSIS device header package (register definitions only, BSD-3-Clause,
`STMicroelectronics/cmsis_device_wb` on GitHub) as a git submodule under `vendor/cmsis-wb/`,
and use only the header definitions from it — no startup files, no HAL app logic from that
package. See `docs/TOOLCHAIN.md`.
