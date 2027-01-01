/*
 * Bok OS linker script — STM32WB55RG, CPU1 (Cortex-M4) side only.
 *
 * Deliberately conservative vs. the full chip capacity (see docs/HARDWARE.md):
 *   - FLASH is capped at 512K of the physical 1M. The wireless-stack binary's actual
 *     footprint depends on the installed FUS/stack version and hasn't been confirmed on
 *     real hardware yet. Revisit this once a target device's flash layout is dumped.
 *   - RAM claims only SRAM1 (192K @ 0x20000000). SRAM2a/SRAM2b are never mapped here —
 *     part of that region is hardware-secured for CPU2, and the rest is the IPCC mailbox.
 *     Bok OS v1 does not talk to CPU2 at all, so it has no business touching SRAM2.
 */

MEMORY
{
  FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 512K
  RAM1  (rwx) : ORIGIN = 0x20000000, LENGTH = 192K
}

/* Top of RAM1 — initial stack pointer. Grows down. */
_estack = ORIGIN(RAM1) + LENGTH(RAM1);

/* Reserve a fixed minimum stack; the linker fails the build instead of silently
 * letting .bss/.data collide with the stack at link time if this doesn't fit. */
_min_stack_size = 4K;

SECTIONS
{
  .isr_vector :
  {
    . = ALIGN(4);
    KEEP(*(.isr_vector))
    . = ALIGN(4);
  } > FLASH

  .text :
  {
    . = ALIGN(4);
    *(.text)
    *(.text*)
    *(.rodata)
    *(.rodata*)
    . = ALIGN(4);
    _etext = .;
  } > FLASH

  /* Start address for .data in flash, used by the startup code's copy loop. */
  _sidata = LOADADDR(.data);

  .data : AT (_etext)
  {
    . = ALIGN(4);
    _sdata = .;
    *(.data)
    *(.data*)
    . = ALIGN(4);
    _edata = .;
  } > RAM1

  .bss :
  {
    . = ALIGN(4);
    _sbss = .;
    *(.bss)
    *(.bss*)
    *(COMMON)
    . = ALIGN(4);
    _ebss = .;
  } > RAM1

  /* Survives a reset: not loaded, not zeroed (kernel/sys.c's boot flags). */
  .noinit (NOLOAD) :
  {
    . = ALIGN(4);
    *(.noinit)
    . = ALIGN(4);
  } > RAM1

  /* Heap: everything left in RAM1 between the end of .bss and the reserved stack region
   * at the top. _sheap/_eheap are consumed by kernel/heap.c's allocator -- see
   * docs/HARDWARE.md's Milestone 3 section for why a bump allocator, not a free-list, is
   * what's actually implemented against these symbols right now. */
  . = ALIGN(8);
  _sheap = .;
  _eheap = ORIGIN(RAM1) + LENGTH(RAM1) - _min_stack_size;

  /* GNU ld only *warns* on a location counter moving backwards -- that's not the hard
   * failure our safety property depends on, so assert it explicitly instead. */
  ASSERT(_eheap > _sheap, "Not enough RAM1 left for heap + stack reserve -- .data/.bss grew too large")

  /DISCARD/ :
  {
    *(.ARM.exidx*)
  }
}
