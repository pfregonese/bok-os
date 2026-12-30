#pragma once

#include <stdbool.h>

/*
 * Infrared TX/RX -- pins and SoC-level facts (PB9 for TX, PA0 for RX, TIM1/AF1 for TX)
 * confirmed against the official firmware's `furi_hal_resources.h` and the real
 * STM32WB55 datasheet's alternate-function table for PB9 (which lists TIM1_CH3N there,
 * not a plain TIM1_CH3 -- PB9 is wired to TIM1's *complementary* channel 3 output, not
 * its main one). The timer-mode register semantics (PWM mode 1, complementary-output
 * polarity, BDTR.MOE) are standard advanced-control-timer (TIM1/TIM8-class) behavior per
 * RM0434, not chip-specific -- same category of fact as the scheduler's PendSV/EXC_RETURN
 * research, not something that needed a Flipper-specific source.
 *
 * TX: a fixed 38kHz/33%-duty carrier on TIM1 CH3N (PB9) -- not yet the full burst/space
 * protocol encoding (DMA-driven mark/space timing) real IR remote protocols need; this
 * first slice only proves the carrier itself comes out of the LED at all.
 * `ir_tx_set_enabled()` just gates BDTR.MOE, the advanced-timer "master output enable"
 * bit designed for exactly this kind of on/off control without reconfiguring the timer.
 *
 * One real uncertainty, called out rather than silently assumed: CCER.CC3NP is set so
 * CH3N's duty cycle matches CCR3/( ARR+1) directly (33% high), based on RM0434's
 * "CCxNP=0 -> OCxN=OCxRef" wording plus the dead-time generator's inherent inversion of
 * the complementary channel when only CCxNE (not CCxE) is enabled -- if the IR LED
 * doesn't visibly glow under a phone camera, flipping CC3NP is the first thing to try.
 *
 * RX: PA0 read as a plain GPIO input (no input-capture timer yet -- same "polling first,
 * interrupt-driven later" precedent Milestone 2's buttons already set). The onboard
 * receiver demodulates the 38kHz carrier itself; Bok OS just reads whatever baseband
 * level it outputs.
 */

void ir_init(void);

/* Gates BDTR.MOE -- true starts the 38kHz carrier on the IR LED, false stops it
 * (output tri-stated, not just driven low -- MOE=0 disables the output stage entirely). */
void ir_tx_set_enabled(bool on);

/* Raw level of the IR receiver's demodulated output pin (PA0). Polarity (active-high or
 * active-low during a detected burst) isn't asserted here -- not yet confirmed against a
 * real receiver datasheet or firmware source, left for the caller/self-test to interpret
 * empirically. */
bool ir_rx_read(void);
