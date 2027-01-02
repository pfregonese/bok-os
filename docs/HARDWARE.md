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
| Display      | ST7567, 128x64, 1.4" | SPI2 ("bus D") | Confirmed. Driver written (`kernel/display.c`) — see dedicated section below for init sequence/timing sourcing. |
| Sub-GHz      | CC1101      | SPI1 ("bus R") | TI chip, fully public datasheet, realistic to drive from scratch. Shares this bus with NFC (below), not with display/SD. |
| NFC          | ST25R3916   | SPI1 ("bus R") | **Corrected 2026-12-30** — previously documented here as SPI2/bus D, which was wrong; confirmed directly from `furi_hal_spi_config.c`'s `furi_hal_spi_bus_handle_nfc` struct (`.bus = &furi_hal_spi_bus_r`). Shares bus R with CC1101, at the same 8MHz but a *different* SPI mode — mode 1 (CPOL=0, CPHA=1), confirmed directly from the ST25R3916/7's own datasheet (DS12484: "clock polarity of 0, a clock phase of 1"), not just inferred from the `preset_2edge_low_8m` preset name (an earlier pass here guessed "mode 2" from that name alone and got it wrong — fixed once the real datasheet was actually read). The ISO14443 stack on top of the chip itself is still the hardest driver in this project. |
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
| CC1101 GDO0 (interrupt/status) | PA1 | `furi_hal_resources.h` |
| NFC (ST25R3916) CS | PE4 | `furi_hal_resources.h` |
| SD card CS | PC12 | `furi_hal_resources.h` |
| SPI "bus R" (CC1101 + NFC) SCK/MISO/MOSI | PA5 / PB4 / PB5 | on **SPI1**, **AF5** (`furi_hal_spi_config.c`). CC1101 is mode 0 (`preset_1edge_low_8m`), NFC is mode 1/CPOL=0,CPHA=1 (confirmed from the ST25R3916/7 datasheet itself, not the preset name) — same bus, same 8MHz, different mode. |
| SPI "bus D" (display + SD) SCK/MISO/MOSI | PD1 / PC2 / PB15 | on **SPI2**, **AF5** (`furi_hal_spi_config.c`) |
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

## Display bring-up (ST7567, confirmed against real init code — not a generic datasheet guess)

A generic ST7567 datasheet describes a *range* of valid bias/regulation-ratio/contrast
settings — the specific values that work depend on the physical LCD glass, not just the
controller chip. Confirmed instead against the official firmware's actual display bring-up
code (`lib/u8g2/u8g2_glue.c`, `lib/u8g2/u8x8_display.c`, `lib/u8g2/csrc/u8x8_cad.c` — read
as hardware-fact reference, same boundary as the pin map above; `kernel/display.c`'s driver
code itself is original):

- **Reset**: active-low, two 1ms phases (high→low→high, 1ms each), then 1ms settle before
  sending any command.
- **SPI**: mode 0 (CPOL=0, CPHA=0), ~4MHz (confirmed as the reference clock target; Bok OS
  derives it as APB1(64MHz)/16).
- **Init command sequence**: software reset → bias 1/9 → seg direction normal → COM
  direction reversed → start line 0 → regulation ratio → set EV (contrast, 2-byte "command"
  — both bytes go out with DC=0, confirmed from `u8x8_cad_001`, not DC=1 like pixel data) →
  power control (booster+regulator+follower on).
- **Easy-to-miss gotcha**: that init sequence alone leaves the display powered but **off**.
  Turning it on is a separate step (`ALL_PIXEL_ON` normal + `ON_OFF|1`) that the reference
  calls "power save off" — a plausible dead-end if you stop at a generic datasheet's init
  table and never noticed the real driver sends more than that.
- **Contrast/regulation-ratio are glass-calibrated per hardware revision** — the official
  firmware branches on a hardware-version read Bok OS doesn't have (`CONTRAST_MGG=28,
  RR=6` vs `CONTRAST_ERC=32, RR=5`). Bok OS fixes on the ERC pair as a starting point.
  If the picture looks too light/dark on real hardware, re-sending `SET_EV` with a
  different contrast byte is cheap to try live.
- **Framebuffer**: 8 pages × 128 columns, bit 0 = top row of each page's 8 pixels — the
  standard orientation for this controller family.

## Scheduler context switch (Milestone 3) — ARM architecture facts, not CMSIS

`kernel/task.c`'s context switch is the one piece of Bok OS that needed the ARMv7-M
Architecture Reference Manual directly rather than CMSIS headers or the official firmware
— CMSIS gives register *definitions*, not the exception entry/return *behavior* this
depends on. Confirmed facts, cross-checked against the vendored `core_cm4.h` where
possible (e.g. it independently defines `EXC_RETURN_THREAD_PSP` as the exact same
`0xFFFFFFFD` value derived here, which is reassuring corroboration even though the code
doesn't end up using that macro directly):

- **Exception entry** pushes `R0,R1,R2,R3,R12,LR,PC,xPSR` (in that order, R0 lowest
  address) onto whichever stack — MSP or PSP — was active in Thread mode just before the
  exception, *before* the handler's own code starts running. The handler itself then
  always executes on MSP regardless (Handler mode is architecturally always MSP), which
  is exactly why calling an ordinary C function (`scheduler_pick_next()`) from inside
  `PendSV_Handler` via `bl` is completely safe — it uses MSP, untouched by whatever PSP
  bookkeeping the handler is doing around it.
- Hardware does **not** auto-stack `R4-R11` — software must push/pop those itself,
  immediately below the hardware frame.
- `BX` to `0xFFFFFFFD` (`EXC_RETURN_THREAD_PSP`) only gets its special "pop the frame,
  switch to PSP, resume" behavior when executed **from an active exception** (Handler
  mode). Executed from ordinary Thread-mode code, it's just a branch to a nonsensical
  address. This is exactly why `scheduler_start()` — launching the very first task, not
  returning from a real exception — can't use that trick: it sets `PSP` and
  `CONTROL.SPSEL` by hand and jumps to the task's entry point directly instead.
- **Race window in `scheduler_start()`**: every *later* switch is protected from SysTick
  racing PendSV by the two sharing the same (lowest) priority — equal-priority exceptions
  never nest, so a switch already in progress always finishes first. The one-time
  bootstrap in `scheduler_start()` isn't itself an exception handler, so it has no such
  protection; it masks interrupts (`cpsid i`) for the few instructions where `PSP` is set
  but `CONTROL.SPSEL` isn't yet (or vice versa), re-enabling them (`cpsie i`) only once
  both are consistent.
- **No FPU context is saved or restored.** Correct only as long as no task uses floating
  point — nothing in Bok OS does yet. If that changes, this needs updating to handle lazy
  FP stacking (`EXC_RETURN` bit 4) before any task touches a `float`.

## SD card (Milestone 4) — public spec, two facts confirmed against real working code

`kernel/sdcard.c` implements SD-over-SPI against the public SD Simplified Physical Layer
Specification (command frame format, R1/R3/R7 response shapes, the CMD0→CMD8→ACMD41→CMD58
bring-up sequence, data tokens) — none of that is Flipper-specific. Two things a generic
spec summary doesn't pin down, confirmed instead against the official firmware's actual
working code (`targets/f7/furi_hal/furi_hal_sd.c`, read as a hardware-fact reference, same
boundary as the pin map and display bring-up elsewhere in this project):

- **SD_CS = PC12, SD_CD = PC10.** Card detect is active-low with an internal pull-up
  (confirmed from the official firmware's own `furi_hal_sd_is_present()`): the switch
  pulls the pin low when a card is physically present, pulled high otherwise.
- **Clock speed**: 2MHz during the CMD0..CMD58 bring-up sequence, 16MHz after — both
  match the official firmware's own SPI presets exactly
  (`furi_hal_spi_bus_handle_sd_slow` / `_fast`). Both use SPI mode 0, same as the display.
- SD/SDHC/SDXC address blocks directly by block number; older SDSC cards address by byte
  offset (`block_number * 512`) and need an explicit `CMD16` to fix the block length —
  `sd_high_capacity` (set from the CCS bit in CMD58's OCR response) branches on this.
- Only the "v2" bring-up path (cards that respond to CMD8) is implemented. Genuinely
  ancient pre-2006 cards are a documented gap (`SD_ERR_CMD8_REJECTED`), not silently
  mishandled.

Two real bugs caught while building this:

- `spi2_write()` never read back the RX side of a full-duplex SPI transfer. Every byte
  shifted out also shifts one in — never draining it risks the RX FIFO overrunning
  (`OVR`). Apparently harmless for the display (which never reads anything back, and OVR
  doesn't affect what's already gone out on MOSI), but still wrong; fixed by routing all
  SPI traffic through one `spi2_transfer()` that always drains RX, even when the caller
  only cares about what it sent.
- `gpio_init_af()` always configured AF pins with no pull resistor, including MISO — but
  MISO floats whenever no slave is actively driving it (between a command's bytes and a
  card's response, or any time nothing's selected), and a floating input reads
  electrical noise. Confirmed from the official firmware's own SD bus setup
  (`furi_hal_sd.c`'s `sd_spi_bus_rise_up()` uses `GpioPullUp` on MISO, not no-pull) and
  from its USART1 config too (`furi_hal_serial.c` — both TX *and* RX use `GpioPullUp`,
  not just RX as the more obvious guess would've been). This is almost certainly what
  several genuinely intermittent, run-to-run-inconsistent SD/FatFs failures actually
  were — a floating-input noise problem looks exactly like non-deterministic flakiness,
  not like a deterministic logic bug, which is what made it hard to pin down from the
  symptom alone. `gpio_init_af()` now takes an explicit pull argument instead of forcing
  none, same as `gpio_init_input()` already did.

Also hardened while fixing the above: the display and SD card share this bus at different
clock speeds, and neither driver was re-asserting its own required speed before each of
its own transactions — each just trusted that whatever the previous user left the bus at
was still correct. `display_init()`/`display_flush()`/`display_set_contrast()` and
`sd_read_block()`/`sd_write_block()` all now explicitly set their own speed first. Not
load-bearing for today's strictly sequential tests (where `sd_init()` always happens to
run again immediately before any raw block access), but necessary once real app code
interleaves display updates with file I/O instead of doing one then the other.

**Worth being precise about what the MISO pull-up actually fixed and didn't**: even after
that fix, a real card still failed to mount with the exact numeric `FR_NO_FILESYSTEM`
(13) — confirmed by adding numeric FRESULT codes to the test's failure messages rather
than guessing from a plain "FAIL". That turned out to be a separate, genuine finding, not
a symptom of the pull-up issue: the card is formatted exFAT, which `include/ffconf.h`
hadn't enabled yet (`FF_FS_EXFAT=0`). Fixed by turning on `FF_FS_EXFAT`/`FF_USE_LFN` (the
former requires the latter) and vendoring `ffunicode.c`, which LFN needs. That pulled in a
64-bit divide (exFAT's larger file-size fields) that the Cortex-M4 has no native
instruction for — `__aeabi_uldivmod`, a `libgcc` compiler-support routine, not part of
`libc`/newlib. `-nostdlib` excludes `libgcc` too by default, same as it excludes `newlib`;
fixed by linking `-lgcc` back in specifically — after the object files that reference it,
not folded into the flags that precede them, since `ld` only pulls a library symbol a
preceding object has already created a need for.

## CC1101 Sub-GHz (Milestone 5) — fully public datasheet, nothing guessed from reference firmware

Unlike every driver so far, the CC1101's own protocol is confirmed directly against its
public TI datasheet (SWRS061I), not against the Flipper firmware — only the pin map
(CS=PD0, GDO0=PA1) and bus assignment (SPI1 "bus R", mode 0, 8MHz) came from
`furi_hal_resources.h`/`furi_hal_spi_config.c`.

- **Header byte format**: every SPI transaction starts with one header byte — R/W bit
  (bit 7), burst bit (bit 6), 6-bit address. Config registers (0x00-0x2E): single access
  is `addr`/`addr|0x80` (write/read), burst is `addr|0x40`/`addr|0xC0`. Addresses
  0x30-0x3D are special: burst bit *clear* on write means "command strobe" (SRES=0x30,
  SIDLE=0x36, SNOP=0x3D, etc. — Table 42), burst bit *set* on read means "status
  register" instead (PARTNUM=0xF0, VERSION=0xF1 — Table 44/45). Same base address,
  different meaning depending on R/W+burst, not a typo.
- **CSn/SO handshake**: the MCU must wait for SO (shared pin with MISO) to go low after
  pulling CSn low, before sending the header byte — this is `CHIP_RDYn` clearing,
  confirmed in the chip status byte's bit 7. Skipping this wait is the kind of mistake
  that "mostly works" (crystal's usually already stable) until it doesn't. An SRES
  strobe needs the same wait a second time afterward, since reset restarts the crystal.
  Power-up-specific extra steps (SCLK=1/SI=0, double CSn toggle — datasheet section
  19.1.1) are **not** needed here: Bok OS never controls CC1101's power rail, the chip's
  already been running since the Flipper's own power-on, so the simpler "manual reset"
  path (section 19.1.2 — just CSn low/wait-SO-low/SRES/wait-SO-low again) applies.
- **First observable test** (`cc1101_self_test()` in `kernel/main.c`): reset the chip,
  then read back the PARTNUM (always 0x00 on every real CC1101 — Table 44) and VERSION
  (varies by die revision, so shown rather than pass/fail-compared, same "show the real
  number" call Milestone 4 made for FRESULT codes) status registers. A genuinely
  non-responding bus (nothing driving MISO, SPI1 wiring wrong, etc.) reads back 0xFF —
  the idle SPI filler byte — not 0x00, so this test is more than "something came back":
  it specifically confirms the chip itself is on the other end of the wire.
- `kernel/spi1.c`/`include/spi1.h` is the new SPI1 "bus R" driver, structurally parallel
  to `kernel/spi.c` (SPI2/"bus D") — software NSS, blocking full-duplex transfer, same
  CR2 8-bit/FIFO-threshold pairing. The one real difference: bus R's two devices want
  *different* SPI modes (CC1101 mode 0, NFC mode 1), so `spi1_set_mode()` exists where
  bus D only ever needed a baud-rate switch. `spi1_miso_level()` is the one bus-D driver
  doesn't have an equivalent of — CC1101 needs to read the raw MISO/SO pin state outside
  of a normal SPI transfer for the CSn/SO handshake above; GPIO IDR reflects the pin's
  real electrical level regardless of whether SPI1 currently owns its alternate
  function, so this works without reconfiguring the pin.
- **RSSI readout** (`cc1101_set_frequency_433_92mhz()` / `cc1101_enter_rx()` /
  `cc1101_read_rssi_dbm()`): tunes to 433.92MHz (`FREQ2:FREQ1:FREQ0 = 0x10:0xB0:0x71`,
  the exact word `round(433.92MHz * 2^16 / 26MHz)` with the Flipper's real CC1101
  crystal — 26MHz, confirmed from the official firmware's own frequency-correction code,
  *not* the STM32's unrelated 32MHz HSE), strobes SIDLE then SRX, and reads the RSSI
  status register — converted to dBm via the datasheet's exact procedure (section 17.3):
  treat the byte as unsigned 0-255, subtract 256 first if it's ≥128, divide by two, then
  subtract the RSSI_offset (74dB, confirmed the same value at both 433MHz and 868MHz —
  Table 31). The .5dB resolution the real formula supports is dropped to a whole number
  (Bok OS's font has no `.` glyph yet); a `-` glyph was added since virtually every real
  RSSI reading is negative. This is the first thing Bok OS does that's actually *radio*
  rather than SPI bus-protocol correctness — confirmed on real hardware by a changing,
  physically plausible number (not a disconnected-bus constant), not by a fixed test
  vector, since there's no way to stage a known RF test signal remotely.

## IR TX/RX (Milestone 5) — pins from reference firmware, timer semantics from RM0434

- **Pins**: TX=PB9, RX=PA0 -- confirmed from the official firmware's own
  `furi_hal_resources.h`. Both are distinct from every pin used by any earlier
  milestone (no conflicts to check for).
- **TX timer**: PB9's alternate-function table on the real STM32WB55 datasheet lists
  `TIM1_CH3N` at AF1 -- not a plain `TIM1_CH3`. This matters: PB9 is wired to TIM1's
  *complementary* channel 3 output, an advanced-control-timer (TIM1/TIM8-class) feature
  that plain general-purpose timers don't have. Two consequences that are easy to miss
  and specific to this timer class: (1) `BDTR.MOE` ("main output enable") must be set or
  *no* TIM1 output reaches its pin at all, regardless of any other register being
  correctly configured -- a classic advanced-timer gotcha; Bok OS uses this bit directly
  as the TX on/off switch (`ir_tx_set_enabled()`), since it's designed for exactly this.
  (2) The complementary channel's active sense isn't simply "the same as the main
  channel" -- RM0434: `CCxNP=0` means `OCxN=OCxRef` directly, but the dead-time generator
  independently computes OCxN as an inversion of OCxRef whenever only the complementary
  output (not the main one) is enabled, which is Bok OS's case (CH3 main is unrouted on
  this board). Setting `CC3NP=1` puts CH3N back in phase with the straightforward
  "high while CNT<CCR" intuition. **This specific interaction is the one fact in this
  driver sourced from general advanced-timer architecture (RM0434) rather than a
  Flipper-specific reference** -- if the IR LED doesn't visibly glow under a phone
  camera (a real, standard way to check any IR LED -- most phone sensors see near-IR as
  a faint white/purple glow even though the human eye can't), flipping `CC3NP` is the
  first thing to try.
- **Carrier**: fixed 38kHz/33% duty, APB2 (64MHz, PSC=0) with ARR=1683 -> actual
  38,004.75Hz, ~0.01% off nominal -- well inside any real IR receiver's demodulator
  bandpass. This is deliberately just the carrier, not yet the burst/space mark-timing a
  real IR remote protocol needs (that's DMA-driven in the official firmware -- a
  meaningfully bigger lift, left for a later slice).
- **RX**: PA0 polled as a plain GPIO input (pull-up -- a defensive choice given no
  confirmed source for the real receiver's idle level, not an asserted hardware fact,
  same category of caution as the MISO pull-up finding in Milestone 4), not yet
  input-capture-timer-driven -- same "polling first" precedent Milestone 2's buttons
  already set for this project. The self-test counts toggle edges over a short window
  rather than doing a pass/fail check, so a real remote held nearby and pressed produces
  a visibly different (larger) number than ambient idle, without needing to actually
  decode a protocol yet.

## ST25R3916 NFC (Milestone 5) — fully public datasheet (DS12484), like CC1101

The hardest driver in this project (real ISO14443-A anticollision/select logic is still
ahead), but its own SPI register-access protocol is just as fully documented as
CC1101's, and is confirmed directly against ST's real datasheet rather than guessed.

- **SPI mode correction**: see the "bus R" pin-map row above and `include/spi1.h` — this
  bus's NFC mode was wrong (documented as mode 2) until this slice, when actually reading
  DS12484 (rather than inferring from a Flipper preset's name) showed it's mode 1
  (CPOL=0, CPHA=1). Fixed before writing any code that would have depended on it.
- **SPI header format** (DS12484 Table 11): bits 7:6 select the operation —
  `00`=register write, `01`=register read, `11`=direct command (no register space-B
  prefix byte, 0xFB, needed for anything in this first slice). Register write/read take
  bits 5:0 as a 6-bit address (0x00-0x3F); direct commands are given as complete,
  ready-to-send byte values in the datasheet's own command table (e.g. `0xC0` for
  "Set default"), not something to construct from separate mode+code fields. Unlike
  CC1101, there's no CSn/SO "wait for ready" handshake documented — DS12484 doesn't
  describe one, so none is implemented.
- **Reset**: the "Set default" direct command (`0xC0`) — DS12484 section 4.4.1 confirms
  it puts the chip back into its exact power-up state (stops all activity, resets every
  register, clears collision bits), the closest real equivalent to CC1101's SRES.
- **First observable test** (`nfc_self_test()`): read the read-only IC_IDENTITY register
  (address 0x3F). Its top 5 bits are a fixed chip-family code — `0b00101` for every
  ST25R3916/7 regardless of die revision (DS12484 Table 117) — while the bottom 3 bits
  (revision) vary, so like CC1101's VERSION, the raw value is shown rather than exactly
  compared. Same role as CC1101's PARTNUM/VERSION test: confirm the chip itself is
  really on the other end of the wire before building anything harder on top.
- **Waking a card after an encrypted frame** (found on the device 2027-01-02): with `antcl` set,
  the chip shifts the answer by the odd-bit count left in register 0x23 by the last transmission.
  A 36-bit frame leaves 4, and ATQA `04 00` arrives as `40 00 08`. Write 0 there before WUPA.
- **Field-on + REQA** (`nfc_field_on_iso14443a()` / `nfc_poll_for_tag()`): the chip has
  built-in direct commands for exactly this — "NFC initial field ON" (`0xC8`, performs
  its own RF collision-avoidance sequence and switches the field on) and "Transmit REQA"
  (`0xC6`, generates the correct 7-bit ISO14443A short frame itself) — so this doesn't
  need a hand-rolled bit-level frame encoder yet. Sequence, every step confirmed against
  DS12484: write Operation control register (`0x02`) with `en`+`rx_en`+`en_fd_c0` (the
  datasheet explicitly requires `en_fd_c<1:0>=01` "when using NFC field on commands" in
  reader mode); poll the Main interrupt register (`0x1A`, read-clears-on-read) for the
  oscillator-stable bit `I_osc`, since the Mode register can only be written once that's
  set (Table 22 footnote); write Mode register (`0x03`) to select ISO14443A initiator
  mode; issue field-on; issue Transmit REQA; poll Main interrupt register again for
  `I_rxe` (end of receive); if set, FIFO status register 1 (`0x1E`) gives the exact
  byte count to read back out of the FIFO (mode byte `0x9F`).
  **Known real limitation, not hidden**: no TX-driver/regulator analog calibration is
  done here — the official firmware loads an extensive board-matched analog
  configuration table to do that, a meaningfully bigger undertaking deferred to a later
  slice. This first attempt runs on the chip's reset-default analog settings, so the
  field it produces may be weaker than a properly tuned one; a real tag may need to be
  held very close (or might not respond at all yet) even though the digital sequence
  above is correct.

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

### Reading and writing cards

- Cards are talked to with the chip's own parity handling off (ISO14443A register `0x05`,
  `no_tx_par` and `no_rx_par`) and frames sent as plain bits, nine to a byte. MIFARE Classic
  scrambles its parity bits along with the data, so the chip can't check them; tags use the same
  path to keep one code path. Transmit length is a bit count (`0x22`/`0x23`); received length is
  FIFO status 1 and 2 (`0x1E`/`0x1F`), whose bits 3:1 say how many bits the last byte holds. A
  card's "yes" is only 4 bits long.
- A MIFARE Classic card that refuses anything goes silent until it is woken and selected again, so
  every failed key or block is followed by a fresh selection.
- `tools/fake_card.h` answers like these cards, bit for bit, for the tests, the simulator and the
  website. The cipher itself is checked against a published recording of a real card.
