# Bok OS Roadmap

Ordered by hardware dependency, not by "cool factor." Each milestone should end with
something observably true on real hardware (LED toggles, pixel on screen, byte over UART)
before moving to the next. No milestone is "done" until it survives a power cycle.

## Milestone 0 — Safety net
- [ ] Acquire an SWD probe (ST-Link V2/V3 clone, or Flipper's own debug header is SWD-capable
      with a cheap ST-Link clone wired to it).
- [ ] Full flash dump of the stock firmware via OpenOCD (`docs/TOOLCHAIN.md` has the command).
      Store it outside the repo, in at least two places.
- [ ] Confirm the dump is restorable (reflash it, confirm the stock OS still boots) before
      ever flashing custom code.

## Milestone 1 — It's alive
- [ ] Vendor CMSIS device headers for STM32WB55 (register definitions only — no HAL app code).
- [ ] Linker script: vector table + flash/SRAM1 regions, confirmed against RM0434.
- [ ] Startup code: vector table, reset handler, `.data` copy, `.bss` zero, jump to `main`.
- [ ] Clock init: HSE → PLL → SYSCLK. Flipper Zero uses a 32 MHz HSE crystal (shared
      requirement with the radio core) — verify against the schematic once hardware is in hand.
- [ ] GPIO: toggle the status LED or drive one GPIO observable on a multimeter/scope.
- [ ] SysTick running, confirmed via GPIO toggle at a known frequency on a scope/logic analyzer.

## Milestone 2 — Can see, can talk
- [ ] UART debug console (there's a debug header on the Flipper Zero PCB) — this becomes the
      primary debugging tool for everything after this point.
- [ ] Display driver: SPI init + the LCD controller's init sequence, framebuffer, basic
      bitmap/text blit. Confirm against the schematic which controller is actually populated.
- [ ] Buttons: GPIO polling first, EXTI interrupt-driven second.

## Milestone 3 — Kernel core
- [ ] Simple heap (free-list or bump allocator sized to what SRAM1 actually has left after
      stack/BSS).
- [ ] Cooperative scheduler (explicit yield) — ship this before attempting preemption.
- [ ] Preemptive scheduler: SysTick-driven, PendSV context switch, per-task stacks.
- [ ] Minimal syscall/trap boundary if user/kernel separation is wanted (optional — a
      single-privilege-level kernel is a legitimate design choice for a hobby OS too).

## Milestone 4 — Storage
- [ ] SD card driver in SPI mode (command set, response parsing, block read/write).
- [ ] Filesystem: vendor FatFs (MIT-licensed, standard for exactly this use case) rather than
      hand-rolling FAT — reserve from-scratch effort for the kernel/drivers, not re-deriving a
      30-year-old spec.

## Milestone 5 — The actual Flipper features
- [ ] CC1101 Sub-GHz driver (SPI, well-documented chip, realistic to do fully from scratch).
- [ ] IR TX (timer PWM) and RX (input capture).
- [ ] ST25R3916 NFC driver (SPI) + a minimal ISO14443-A read path. This is the hardest driver
      in the list — budget real time for it.
- [ ] USB device mode (CDC-ACM for a serial console over USB is the realistic first target;
      DFU-style custom bootloader is a later, separate project).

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
