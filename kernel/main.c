/*
 * Bok OS entry point.
 *
 * Milestone 1 (clock, GPIO, SysTick) and Milestone 2 (buttons, UART, display) all
 * confirmed on real hardware (2026-12-30):
 *   - boot chain + clock_init()'s HSE->PLL sequence: the chip has to get through all of it
 *     before main() runs at all, confirmed by every test below actually executing.
 *   - SysTick/64MHz clock accuracy: the boot-time buzz, timed with a stopwatch, lands at
 *     ~2 real seconds against the delay_ms(2000) call.
 *   - buttons + vibration motor: pressing a button buzzes it, immediately, correctly.
 *   - the display: the test pattern (border + four corner squares) is visible on screen.
 *
 * One real debugging detour along the way, worth remembering: dfu-util's ":leave" jump
 * into freshly-flashed firmware is a CPU-level reset, not a true power-on reset. After
 * many consecutive reflashes without a full power cycle, this build (and the
 * already-proven-correct earlier build) both started failing in ways that looked like real
 * bugs -- a full power cycle (unplug, hold BACK alone 30s per Flipper's own
 * documentation/KeyCombo.md, replug) fixed it immediately, no code involved. See
 * docs/TOOLCHAIN.md. If something that worked before suddenly doesn't, try that first.
 */

#include "buttons.h"
#include "display.h"
#include "gpio.h"
#include "systick.h"
#include "usart.h"

void clock_init(void);

static const GpioPin VIBRO = {GPIOA, 8};

/* Border + four corner squares: touches every page (all 8) and both edge columns, so a
 * blank or garbled screen is immediately obvious rather than looking "close enough." */
static void draw_test_pattern(void) {
  display_clear();
  display_fill_rect(0, 0, DISPLAY_WIDTH, 1, true);
  display_fill_rect(0, DISPLAY_HEIGHT - 1, DISPLAY_WIDTH, 1, true);
  display_fill_rect(0, 0, 1, DISPLAY_HEIGHT, true);
  display_fill_rect(DISPLAY_WIDTH - 1, 0, 1, DISPLAY_HEIGHT, true);
  display_fill_rect(0, 0, 10, 10, true);
  display_fill_rect(DISPLAY_WIDTH - 10, 0, 10, 10, true);
  display_fill_rect(0, DISPLAY_HEIGHT - 10, 10, 10, true);
  display_fill_rect(DISPLAY_WIDTH - 10, DISPLAY_HEIGHT - 10, 10, 10, true);
  display_flush();
}

int main(void) {
  clock_init();
  systick_init();
  usart1_init();
  buttons_init();
  gpio_init_output(&VIBRO);
  display_init();

  usart1_puts("Bok OS: boot chain + clock + buttons + UART + display up.\r\n");

  draw_test_pattern();

  /* Boot-time SysTick/clock check -- see file comment above. */
  gpio_set(&VIBRO);
  delay_ms(2000);
  gpio_clear(&VIBRO);

  uint32_t last_heartbeat = systick_millis();

  for (;;) {
    if (any_button_pressed()) {
      gpio_set(&VIBRO);
    } else {
      gpio_clear(&VIBRO);
    }

    uint32_t now = systick_millis();
    if ((now - last_heartbeat) >= 1000) {
      last_heartbeat = now;
      usart1_putc('.');
    }
  }
}
