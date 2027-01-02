# Bok OS Roadmap

Ordered by hardware dependency, not by "cool factor." Each milestone should end with
something observably true on real hardware (LED toggles, pixel on screen, byte over UART)
before moving to the next. No milestone is "done" until it survives a power cycle.

## Milestone 0 — Safety net
- [x] No hardware purchase actually required to get started: the STM32WB55's ROM USB DFU
      bootloader is reachable over the stock USB-C cable (hold OK at reset — confirmed from
      Flipper's own `documentation/KeyCombo.md`), and reads aren't blocked (confirmed RDP
      Level 0 from the official firmware's own `scripts/ob.data`). `docs/TOOLCHAIN.md` has
      both this path and the optional SWD-probe path (needed later for real breakpoint/
      register debugging, not for getting Bok OS onto the device at all).
- [x] qFlipper's standard Backup done (internal storage / settings / Dolphin data) — covers
      personal data, confirmed on a separate machine.
- [x] Raw flash dump done and verified (valid vector table, readable firmware strings,
      correct size) — `backups/stock_firmware.bin`, SHA-256
      `b68d565392051ebf9afd5d720d10d85e12a4d8bbdffc316fb0dc20a8881e779`. 880,640 bytes, not
      the full 1MB: the device's own option bytes (`SFSA=0xD7`) confirmed the non-secure/
      secure boundary sits at exactly `0x080D7000` — the wireless-stack region beyond that
      is walled off from the bootloader by hardware, independent of RDP level, and was never
      going to be touched by Bok OS's own flash claim anyway.
- [x] Copy stored off this machine too (`~/backups/bok-os/`, picked up by the existing
      nightly Pi pull — see `reference_pf_server_scripts_secrets`-adjacent infra, not
      specific to this project).
- [ ] **Not actually done, despite the ordering above implying it was:** confirm the dump
      restores a working stock boot. Bok OS got flashed (2026-12-30) before this step ever
      ran — the backup's bytes were verified valid, but the *restore path* itself is still
      unverified. Worth doing now, deliberately, rather than discovering it doesn't work
      under worse circumstances later. `make check-backup` and `make restore` (2027-01-01) are
      ready for it: restore reads everything back and compares it. Still to do on the device.

## Milestone 1 — It's alive
- [x] Vendor CMSIS device headers for STM32WB55 (register definitions only — no HAL app code).
      Two submodules in the end: `cmsis-wb` (ST, register defs) and `cmsis-core` (ARM's own
      CMSIS_6, for `core_cm4.h` which the former depends on and wasn't obvious up front).
- [x] Linker script: vector table + flash/SRAM1 regions, confirmed against RM0434.
- [x] Startup code: vector table, reset handler, `.data` copy, `.bss` zero, jump to `main`.
- [x] Clock init: HSE → PLL → SYSCLK. 32MHz HSE confirmed (both against RM0434-independent
      public tech specs and the actual Flipper firmware's own `furi_hal_clock.c`) rather than
      assumed; 64MHz PLL config matches that same reference source exactly.
- [x] GPIO driver + vibration motor (PA8) wired up as the observable output.
- [x] **Confirmed on real hardware (2026-12-30):** flashed via USB DFU, device buzzes the
      vibration motor correctly when buttons are pressed/released. For the chip to get that
      far at all, the vector table, reset handler, and `clock_init()`'s full HSE→PLL
      sequence all had to complete without hanging — this is real confirmation, not just
      "it compiles."
- [x] SysTick running at 1kHz via CMSIS's own `SysTick_Config()` — **confirmed on real
      hardware (2026-12-30).** First attempt (an idle on/off pulse, timed off
      `systick_millis()`) was too ambiguous to read by feel and produced a false-negative
      "it's silent" report. Replaced with a single fixed `delay_ms(2000)` buzz at boot,
      retriggerable via the LEFT+BACK hardware-reset combo: timed at ~2 real seconds on a
      stopwatch, matching the 2000ms call almost exactly. Had `clock_init()`'s PLL math been
      wrong and SYSCLK silently stuck at its MSI reset default (~4MHz) instead of 64MHz,
      this would have taken ~30+ seconds instead — so this single result confirms both
      SysTick *and* the clock tree underneath it, not just "didn't hang."
      Milestone 1 is now fully confirmed on real hardware, not just compiling.

## Milestone 2 — Can see, can talk
- [x] UART debug console on USART1 (PB6/PB7, the pins broken out on the GPIO header) — this
      becomes the primary debugging tool for everything after this point.
- [x] Display driver written and **confirmed on a real screen (2026-12-30)**: SPI2 init
      (`kernel/spi.c`), ST7567 init sequence + framebuffer + `display_set_pixel`/
      `display_fill_rect`/`display_flush` (`kernel/display.c`). Init timing, SPI mode, and
      command sequence confirmed against the official firmware's own display bring-up
      code — see docs/HARDWARE.md's dedicated section. Took longer than it should have to
      confirm — a false lead chasing what looked like a display bug turned out to be
      dfu-util's `:leave` not being a true power-on reset (see docs/TOOLCHAIN.md); once a
      proper power cycle happened, the original fixed contrast guess worked fine, no
      display code changes needed at all.
- [x] Character font / text rendering (`kernel/font.c`): original hand-designed 5x7
      bitmap font (not copied from any existing font table), currently just the letters
      needed for the boot splash (B D E H K L O R S W + space) — more glyphs get added as
      Bok OS actually needs to render more text. `font_draw_text`/`font_text_width`
      support arbitrary integer scale, used for the boot splash's 2x "BOK OS" title. Boot
      splash now reads "BOK OS" / "HELLO WORLD" inside a border frame, confirmed on real
      hardware — not a placeholder test pattern anymore.
- [x] Buttons: GPIO polling, pull/inversion per button confirmed against the official
      firmware rather than assumed (Up/Down/Left/Right/Back are pull-up/active-low, OK is
      pull-down/active-high). EXTI interrupt-driven version not yet done — polling only.

## Milestone 3 — Kernel core
- [x] Simple heap written and **confirmed on real hardware (2026-12-30)**: bump allocator
      (`kernel/heap.c`), not a free-list — deliberate for now, see `include/heap.h`'s
      comment for why and when that should change. `_sheap`/`_eheap` come from
      `boot/linker.ld`, sized to whatever's actually left in RAM1 after `.data`/`.bss` and
      the stack reserve, with a hard `ASSERT()` (not just a linker warning) if that
      doesn't fit.
- [x] Cooperative scheduler written and **confirmed on real hardware**: per-task stacks,
      round-robin, explicit `yield()`. `task_vibro_pulse`'s on-hardware behavior (clean
      buzz/pause/buzz/pause, not a stuck-on buzz) is the proof `yield()` itself is correct.
- [x] Preemptive scheduler written and **confirmed on real hardware, first flash, no
      debugging needed**: SysTick-driven (`scheduler_tick()`, hooked into
      `kernel/systick.c`'s `SysTick_Handler`), real PendSV context switch with hand-rolled
      Cortex-M4 register save/restore — see docs/HARDWARE.md's dedicated section for the
      exception-frame/EXC_RETURN research this needed. One context-switch routine is
      shared by task launch, cooperative yield, and preemptive ticks alike, rather than
      three separate mechanisms. Confirmed by the demo below actually proving
      preemption, not just booting without a hard fault — genuinely the highest-risk code
      in the project (hand-written exception-level assembly) working correctly the first
      time it touched real silicon.
- [ ] Minimal syscall/trap boundary if user/kernel separation is wanted (optional — a
      single-privilege-level kernel is a legitimate design choice for a hobby OS too,
      and still the plan for now).
- Demo in `kernel/main.c`, **confirmed on real hardware**: two tasks running
  concurrently — `task_vibro_pulse` pulses the vibration motor in a clean on/off cycle,
  explicitly calling `yield()` while waiting; `task_screen_counter` redraws a live,
  visibly-incrementing counter on the display in a tight loop that deliberately never
  yields. Both ran simultaneously on the actual device — the vibro task's pulse surviving
  despite the other task never cooperating is the real proof preemption works, not just
  "nothing crashed."

## Milestone 4 — Storage
- [x] SD card driver written (`kernel/sdcard.c`): full command set, R1/R3/R7 response
      parsing, single-block read/write. SD_CS/SD_CD pins and the two-speed (2MHz
      init / 16MHz operation) convention confirmed against the official firmware's own
      working code — see docs/HARDWARE.md's dedicated section. Only the "v2" bring-up
      path (CMD8-aware cards) is implemented; pre-2006 cards are a documented gap.
      Self-test added to `kernel/main.c` (read-modify-verify-restore on an arbitrary
      block, not block 0, to avoid touching MBR/filesystem structures) — displays
      "SD TEST OK"/"FAIL" on screen. **Confirmed on real hardware (2026-12-30), first
      flash, no debugging needed**: full bring-up sequence (CMD0→CMD8→ACMD41→CMD58) and
      the read-write-verify round trip both worked correctly against a real card.
- [x] Filesystem: FatFs vendored (BSD-3-Clause, same distribution the official firmware
      itself uses — `STMicroelectronics/stm32-mw-fatfs`) rather than hand-rolling FAT —
      reserved from-scratch effort for the kernel/drivers, not re-deriving a 30-year-old
      spec. `kernel/diskio.c` (glue to `kernel/sdcard.c`) and `include/ffconf.h`
      (configuration: 512-byte fixed sectors, no RTC) are original; `ff.c`/`ff.h` are
      unmodified. Also needed five `<string.h>` functions
      (`memcpy`/`memset`/`memcmp`/`strlen`/`strchr`) that a freestanding `-nostdlib` build
      doesn't get for free — written in `kernel/libc_shim.c` rather than pulling in a real
      C library for five functions. Self-test added to `kernel/main.c`: mount the card's
      existing filesystem (not formatting it), write a small file, read it back, compare.
      **Confirmed on real hardware (2026-12-30)**, after one real finding: a real card
      came back `FR_NO_FILESYSTEM` (13) — turned out to be exFAT-formatted, which wasn't
      enabled yet (`FF_FS_EXFAT`/`FF_USE_LFN` were both off). Fixed by enabling both and
      vendoring `ffunicode.c` (which LFN needs) — see docs/HARDWARE.md for the `-lgcc`
      linking wrinkle that came with it (exFAT's 64-bit divide needs a `libgcc` routine
      `-nostdlib` excludes by default, same as it excludes `libc`). The earlier MISO/
      USART pull-up fix (confirmed against the official firmware, see docs/HARDWARE.md)
      was real and worth keeping, but turned out to be a separate finding from this one —
      worth being honest that it didn't turn out to be *the* fix for this specific result.

## Milestone 5 — The actual Flipper features
- [x] CC1101 Sub-GHz: first slice confirmed on real hardware (2026-12-30). New
      `kernel/spi1.c`/`include/spi1.h` driver for SPI1 ("bus R", shared with NFC), plus
      `kernel/cc1101.c`/`include/cc1101.h` — reset (SRES, with the datasheet's required
      CSn/SO handshake) and a PARTNUM/VERSION status-register read, confirmed against
      the chip's own public datasheet (TI SWRS061I) rather than guessed — see
      docs/HARDWARE.md's dedicated section. **Confirmed on real hardware, repeatable
      across two separate full power cycles**: screen reads "CC1101 V20" — 20 decimal is
      0x14, a real, commonly-seen CC1101 die revision, not 0xFF (the SPI idle filler
      byte a disconnected/non-responding bus would read back instead). SD and FatFs
      self-tests both still pass alongside it — no regression from Milestone 4.
      Second slice also confirmed on real hardware (2026-12-30): tuned to 433.92MHz
      (FREQ2:FREQ1:FREQ0 = 0x10:0xB0:0x71, confirmed against the real 26MHz CC1101
      crystal), entered RX, read RSSI — screen showed "RSSI -115", a physically
      plausible 433MHz noise-floor reading (the datasheet's own RSSI-vs-input-power
      curve bottoms out right around there), not a disconnected-bus constant or
      nonsense value. This is the first thing Bok OS has done that's actually *radio*,
      not just correct SPI bus protocol.
      Remaining for this driver: packet-format register configuration (modulation,
      sync word, packet handling), TX/RX via the FIFOs, and wiring GDO0 (PA1) as a real
      interrupt rather than an unused input.
- [ ] IR TX (timer PWM) and RX (input capture). First slice written: new
      `kernel/ir.c`/`include/ir.h` — fixed 38kHz/33%-duty carrier on TIM1 CH3N (PB9,
      confirmed against the real STM32WB55 AF table and the official firmware's pin
      facts), gated by `BDTR.MOE`; IR RX (PA0) polled as a plain GPIO, counting toggle
      edges over a short window rather than pass/fail. **Partially confirmed on real
      hardware (2026-12-30)**: runs cleanly with no crash/hang and no regression to
      anything earlier (SD/FatFs/CC1101 all still read correctly first), and RX reads a
      clean "IR EDGES 0" with nothing nearby — confirms the pull-up choice prevents
      false triggering from a floating input, same class of finding as the Milestone 4
      SPI MISO pull-up. **Not yet confirmed**: whether the LED actually emits the
      38kHz carrier (needs a phone camera aimed at the IR port specifically, not done
      yet) or whether RX can detect a real remote (needs one held nearby during the
      test window, also not done yet) — the one documented uncertainty worth checking
      first if the LED doesn't visibly glow is the TIM1 complementary-channel polarity
      bit (`CC3NP`) — see docs/HARDWARE.md.
- [x] ST25R3916 NFC driver (SPI) first slice. This is the hardest driver
      in the list — budget real time for it. First slice written: new
      `kernel/nfc.c`/`include/nfc.h` — "Set default" reset + an IC_IDENTITY register
      read, confirmed against the chip's own real datasheet (ST DS12484), same role as
      CC1101's PARTNUM/VERSION test. **Real correction made along the way**: the SPI
      mode for this bus was documented wrong since the bus-R discovery earlier this
      session — guessed as "mode 2" purely from the Flipper preset's name
      (`preset_2edge_low_8m`) without the real chip datasheet in hand. DS12484 states
      its SPI requirement directly ("clock polarity of 0, a clock phase of 1") — mode 1,
      not mode 2. Fixed in `include/spi1.h`/`kernel/spi1.c` before writing any NFC code
      that would have depended on the wrong mode.
      **Confirmed on real hardware (2026-12-30)**: screen reads "NFC ID 42" — 42
      decimal is 0x2A, the *exact* documented default IC_IDENTITY value for a real
      ST25R3916 revision 3.1 chip (DS12484 Table 117), not just a family-code match.
      First-flash success, no debugging needed.
      Second slice written: real field-on (`nfc_field_on_iso14443a()`, the chip's own
      "NFC initial field ON" + ISO14443A reader-mode setup, every register/bit
      confirmed against DS12484) and a real "Transmit REQA" + FIFO-read-the-response
      sequence (`nfc_poll_for_tag()`).
      **Partially confirmed on real hardware (2026-12-30)**: screen read "NFC NONE"
      with no tag held nearby — the correct result (oscillator came up, field-on and
      REQA both executed, no hang/crash, no false-positive tag detection). **Not yet
      tested** with an actual card/tag held against the antenna, so it's still unknown
      whether the documented calibration gap (no TX-driver/regulator tuning yet, see
      docs/HARDWARE.md) prevents a real detection — that's the next thing to check,
      not assumed either way.
      Remaining for this driver: that calibration (if a real card test shows it's
      needed), and the actual anticollision/select sequence to read a real UID.
- [ ] USB device mode (CDC-ACM for a serial console over USB is the realistic first target;
      DFU-style custom bootloader is a later, separate project).

## Milestone 6 — A real GUI
Everything up to here proved each piece of hardware works, one boot-time text line at a
time. This milestone turns Bok OS from "a kernel that runs some tests" into something
you actually navigate and use.

- [x] Menu widget (`kernel/gui.c`/`include/gui.h`): scrollable icon+label list, title
      bar, auto-scroll-to-keep-selection-visible, a scrollbar thumb when the list
      doesn't fit on screen. Built on a small font upgrade (`kernel/font.c`): the full
      A-Z/0-9 set plus menu punctuation (`: . % > < ! ? /`) — earlier milestones only
      had whatever letters that milestone's boot message literally needed.
      `font_draw_text_ex()`/new `icon_draw()` support an `ink` flag so a selected row
      can be drawn light-on-dark over a solid-filled bar, not just always dark-on-light.
- [x] Six hand-drawn 8x8 icons (`kernel/icons.c`) — one per menu item, same
      grid-comment-above-hex-transcription discipline as the font, not generated.
- [x] Screen stack (`kernel/screen.c`/`include/screen.h`): a fixed-depth (8), no-heap
      stack of `Screen` (`on_enter`/`render`/`on_button`) — real "app switching" for a
      kernel with no process model, just enough to let the main menu push into an app
      and Back pop back out.
- [x] Six real screens (`kernel/apps.c`): main menu, and one app each for SUB-GHZ,
      INFRARED, NFC, FILES, SETTINGS, ABOUT. Every driver self-test from earlier in this
      milestone got turned into a live, repeatable app instead of a one-shot boot-time
      snapshot — the Sub-GHz screen shows RSSI updating continuously with a live signal
      bar, not a single number; the IR screen shows a live edges/sec rate and lets OK
      fire a real carrier blast on demand, as many times as wanted; the NFC screen lets
      OK trigger a real field-on + REQA scan repeatedly, not just once; Files does a
      real FatFs `f_opendir`/`f_readdir` listing of the card's root directory (new —
      earlier milestones only ever wrote/read one fixed test file); Settings adjusts
      real display contrast live via Left/Right, calling the same
      `display_set_contrast()` Milestone 2 built but never exposed interactively before.
- [x] Boot sequence rebuilt: a quick animated "frame grows in from center" wipe before
      the familiar BOK OS/HELLO WORLD splash settles (same splash, no longer a static
      instant draw), then a system-check screen showing all five hardware checks
      (SD/FatFs round-trip, CC1101 + NFC chip-identity reads) at once as a checklist,
      not six sequential screens each needing its own multi-second delay just so a
      human had time to read it before the next one overwrote it — genuinely faster
      *and* clearer than the boot sequence every milestone up to now used.
      Builds clean; **not yet confirmed on real hardware** — awaiting a flash + full
      power cycle + actual button-driven navigation through every screen.
- [x] Wipe transition (`kernel/screen.c`): a quick left-to-right wipe-to-black (~70ms)
      runs on every screen_push()/screen_pop(), covering the outgoing screen before the
      incoming one draws — navigation reads as an intentional transition, not an
      instant cut. Also makes the boot sequence's hand-off from the system-check
      screen into the main menu itself a transition, not a jump cut.
- [x] Every app screen's title bar now mirrors its menu icon at the top-right (shared
      `draw_title_bar()` helper in `kernel/apps.c`) — a small deliberate thread tying
      the live app screens visually back to the menu row that launched them.
- [x] Files browser upgraded from a fixed first-4-entries static list to a real
      scrollable listing (up to 16 entries) built on the same `Menu`/`menu_move()`/
      `menu_draw()` widget the main menu uses — Up/Down browse a real card's root
      directory properly now, not a silent truncation.
- [x] **New verification technique**: a small host-side simulator (x86, not ARM —
      kept outside the repo, in scratch space, since it's a development aid, not part
      of Bok OS itself) compiles the *actual* `kernel/font.c`/`kernel/icons.c`/
      `kernel/gui.c` source against a mock `display.h` backend that dumps the 128x64
      framebuffer to an image instead of real SPI, letting the menu/icons/layout
      actually be looked at before a flash + power cycle, not just reasoned about from
      code. Caught two real bugs this way on the first render: the selected row fused
      visually with the title bar when index 0 was selected (no seam between two
      solid-black bars) — fixed with a 1px gap between them; and the Files browser
      showed a folder icon next to every individual file — fixed with a distinct
      file-entry icon (`ICON_FILE_ENTRY`). Both fixed and re-rendered to confirm before
      being flashed to real hardware at all.
- [ ] Still ahead: a battery/clock status element in menu screens (no RTC or
      battery-ADC driver exists yet to back it with real data — not faked in the
      meantime), and actually opening/viewing a file from the Files browser (OK is
      currently a deliberate no-op there, not a fake "do nothing and call it done").

## Milestone 7 — A GUI worth using (2027-01-01)
**Found first: the Milestone 6 GUI never called `buttons_init()`**, so the button pins stayed
in analog mode and every press was ignored. The menu drew and looked frozen. The SPI changes
made for the "freeze" on 2026-12-30 are harmless, but were probably not its cause.

Everything below builds and passes random-input runs in `tools/sim`. On 2027-01-01 it ran on a
real Flipper and the look of the GUI was approved, after a second pass that drew the hen and
home scene with two-pixel lines: single-pixel ones were hard to see on the LCD. The individual
hardware features have **not been reported on one by one**, so they stay unchecked:
- [x] Runs on the device: boot animation, home screen, overall look
- [ ] Buttons: debounced, with long press and repeat (`kernel/input.c`)
- [ ] Backlight and RGB LED (LP5562 over the new I2C driver), brightness, auto-off
- [ ] Battery level and charging (BQ27220)
- [ ] Clock (RTC) and setting the time
- [ ] Sound and vibration
- [ ] Sub-GHz signal meter and sweep. Two real bugs fixed: the antenna switch was never set
      (the chip was isolated from the antenna), and the synthesizer was never calibrated. The
      -115dBm "confirmed" in Milestone 5 was therefore only the chip's own noise
- [ ] Infrared learn, save and replay
- [ ] NFC card detection. Also fixed: `spi1_init()` left its remembered SPI mode stale
- [ ] Files, text/hex viewer, settings saved to SD, both games
- [ ] Update mode from Settings, or by holding Left while starting
- [ ] Turning off: hold Back anywhere, or Settings > Turn off (BQ25896 ship mode). Hold Back to
      turn on again
- [ ] Living home screen: feed the hen (Down), night sky, battery reactions; animated menu icons
- [ ] Bold text throughout, and Settings > Animations to skip the splash, slides and moving icons
- [ ] Watchdog and crash recovery; three crashes in a row go to the ROM bootloader

The boot check no longer writes to the SD card. It used to overwrite and restore raw block 1000
on every start, which could have damaged a card if power was lost at the wrong moment.

Not done: NFC UID reading, Sub-GHz decoding, USB serial.

## Milestone 8 — More useful, easier to install (2027-01-01)
Built and checked on a computer (`make test`, the simulator, a pretend bootloader in Chrome).
First evening on the device (2027-01-01): the boxes ticked below were confirmed there.
Three faults that only the device could show, all fixed the same evening:
- The ROM bootloader jumps to new firmware without a reset, and the new USB code didn't start
  from that state. Every start now begins with one real reset (`kernel/sys.c`).
- The SD card refused the first command after each screen refresh (they share a bus), which
  looked like an empty card and failed saves. It now gets a clock byte and a ready check first
  (`kernel/sdcard.c`).
- The charger arrived with charging switched off, and nothing turned it back on
  (`kernel/battery.c`). Measured afterwards: 967 mA into the battery.

- [x] NFC: reads a card's type and ID (ISO 14443-A, 4, 7 and 10 bytes). Confirmed with a blank
      MIFARE Classic 1K.
- [ ] NFC: reads what is stored on MIFARE Classic, Ultralight and NTAG cards, saves it to the SD
      card as the official firmware's `.nfc` files, and writes links, text, a saved card or
      nothing at all. Every write is read back (`kernel/nfc_dump.c`, `kernel/app_nfc.c`).
      **Reading and saving confirmed on a real blank MIFARE Classic 1K (2027-01-02)**: 64 of 64
      blocks in about 0.4 s. Still to confirm: writing to a real card, and NTAG/Ultralight.
- [ ] Sub-GHz "Remotes" view: names PT2262/EV1527, CAME, Nice FLO and rolling-code remotes.
      Fixed codes are shown; rolling codes are only named, never shown or kept. Listening only.
- [ ] Infrared: buttons grouped by device, with rename, move and delete.
- [ ] The hen: seven levels, earned by feeding her. Sayings, a dance, eggs and a chick.
- [ ] Lock screen: off, simple (Back three times), or a PIN of 4 to 8 arrows.
- [x] USB: a serial port with files, log, screenshots, button presses and updates
      (`kernel/shell.c`, `tools/bok.py`).
- [ ] A new startup animation, about five seconds, with backlight, LED, sound and vibration.
- [x] Web installer: install, over WebUSB (`site/install.js`), from a Mac.
- [ ] Web installer: putting a backup back, and Windows and Linux.

NFC opens MIFARE Classic sectors with the factory keys and keys the user typed in
(`BOKOS/NFC/keys.txt`), and nothing else: it does not work out keys it wasn't given. It never
writes a card's ID, keys, lock bits or settings, since a mistake there can't be undone.

The PIN keeps casual hands out. It isn't encryption: anyone can take the SD card out, or read the
chip in DFU mode.

## Explicitly deferred / stretch goals
- BLE via the M0+ radio core's IPCC protocol (ST's AN5289 documents the mailbox interface).
  Only attempt after everything above is stable — a mistake here risks corrupting the radio
  core's state in ways that need a full stack reflash (via ST's tools) to recover from.
- A loadable "app" model (what the stock firmware calls .fap files) — only worth building
  once there's a kernel with real memory protection to load untrusted code into.

## Non-goals
- Feature parity with the stock firmware. Bok OS is not trying to replace it.
- Reusing any of the stock firmware's app-layer source. Reading it as a reference for pin
  mappings and sanity checks is fine; copying driver logic defeats the point of the project.
