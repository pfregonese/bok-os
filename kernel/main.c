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
 *   - the display: a bordered boot splash ("BOK OS" / "HELLO WORLD", see kernel/font.c)
 *     is visible on screen.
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
#include "font.h"
#include "gpio.h"
#include "systick.h"
#include "usart.h"

void clock_init(void);

static const GpioPin VIBRO = {GPIOA, 8};

/* The boot splash: a thin border frame (still touches every page/both edge columns, so a
 * garbled screen is still obvious), "BOK OS" at 2x scale, and a classic "HELLO WORLD"
 * underneath it -- every OS's actual first message, and ours. Both lines centered via
 * font_text_width() rather than hand-tuned positions, so this still centers correctly if
 * either string changes later. */
static void draw_boot_splash(void) {
  display_clear();
  display_fill_rect(0, 0, DISPLAY_WIDTH, 1, true);
  display_fill_rect(0, DISPLAY_HEIGHT - 1, DISPLAY_WIDTH, 1, true);
  display_fill_rect(0, 0, 1, DISPLAY_HEIGHT, true);
  display_fill_rect(DISPLAY_WIDTH - 1, 0, 1, DISPLAY_HEIGHT, true);

  const char *title = "BOK OS";
  const char *subtitle = "HELLO WORLD";
  int title_scale = 2;
  int subtitle_scale = 1;

  int title_x = (DISPLAY_WIDTH - font_text_width(title, title_scale)) / 2;
  int subtitle_x = (DISPLAY_WIDTH - font_text_width(subtitle, subtitle_scale)) / 2;

  font_draw_text(title_x, 12, title, title_scale);
  font_draw_text(subtitle_x, 36, subtitle, subtitle_scale);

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

  draw_boot_splash();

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
