#pragma once

#include <stdint.h>

/* Starts SysTick at a 1kHz tick (1ms per interrupt), clocked from the core clock.
 * Must be called after clock_init() -- it hard-codes the 64MHz SYSCLK that
 * clock_init() establishes, rather than reading SystemCoreClock back (Bok OS doesn't
 * define that global; see kernel/clock.c for why). */
void systick_init(void);

/* Milliseconds since systick_init(). Wraps after ~49 days -- fine for now, revisit if
 * Bok OS ever needs to run that long uninterrupted. */
uint32_t systick_millis(void);

void delay_ms(uint32_t ms);

/* Microseconds since boot (wraps after ~71 minutes), safe from any context. */
uint32_t micros(void);
/* Busy-wait; for short hardware timing only. */
void delay_us(uint32_t us);
