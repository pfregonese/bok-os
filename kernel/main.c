/*
 * Bok OS entry point.
 *
 * Milestone 1 (clock, GPIO, SysTick) confirmed on real hardware, plus Milestone 2's
 * buttons/UART/display all written now -- display is the one piece not yet confirmed on
 * a real screen (everything else in this file already was, see below).
 *
 * Confirmed on real hardware (2026-12-30): flashed via USB DFU, buttons correctly mirror
 * onto the vibration motor -- proves the boot chain, clock_init()'s full HSE->PLL
 * sequence, and the GPIO/buttons driver all work, since the chip has to get through all
 * of that before main() even runs.
 *
 * A first attempt at confirming SysTick's exact frequency (an idle on/off pulse, timed
 * off systick_millis()) was too ambiguous to read by feel over an unspecified window --
 * replaced with a single fixed-length boot-time buzz instead, which gives an unambiguous
 * result either way:
 *   - buzzes for ~2 real seconds then stops, buttons respond normally afterward: SysTick
 *     and the 64MHz clock assumption it's built on are both confirmed correct.
 *   - buzzes continuously forever, buttons never respond: systick_millis() isn't actually
 *     advancing (delay_ms()'s wait loop never exits) -- a real bug upstream, not a
 *     measurement ambiguity.
 *   - buzzes for a clearly-not-2-second duration (much longer or shorter): the actual
 *     clock speed differs from the 64MHz clock_init() assumes by roughly that ratio.
 * Use the "LEFT + BACK held ~2s, then release" hardware-reset combo (confirmed in
 * Flipper's own documentation/KeyCombo.md) to re-trigger this on demand without reflashing.
 */

#include "buttons.h"
#include "display.h"
#include "gpio.h"
#include "systick.h"
#include "usart.h"

void clock_init(void);

static const GpioPin VIBRO = {GPIOA, 8};

/* Short buzz pulses, counted -- a stage-reached checkpoint that doesn't depend on the
 * screen working at all or on watching at the exact right moment. Two "nothing happened"
 * reports in a row (blank screen, no buzz either) mean something isn't reaching the parts
 * of main() that were previously proven to work -- this pins down exactly how far
 * execution actually gets, as a count of felt buzzes rather than a timing judgment call. */
static void checkpoint_buzz(int times) {
  for (int i = 0; i < times; i++) {
    gpio_set(&VIBRO);
    delay_ms(150);
    gpio_clear(&VIBRO);
    delay_ms(150);
  }
  delay_ms(500);
}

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

  /* Checkpoint 1: everything already proven working on real hardware up to this point
   * (clock, SysTick, UART, buttons, vibro) completed. Baseline -- should always happen. */
  checkpoint_buzz(1);

  display_init();
  checkpoint_buzz(2); /* display_init() returned without hanging */

  usart1_puts("Bok OS: boot chain + clock + buttons + UART + display up.\r\n");

  draw_test_pattern();
  checkpoint_buzz(3); /* the test-pattern draw + flush returned without hanging */

  /* TEMPORARY diagnostic, not permanent behavior: the screen came back blank with the
   * fixed contrast guess in display_init(), twice now, with no boot buzz either time --
   * meaning something stopped reaching the buzz code entirely, not just a contrast
   * calibration issue. The checkpoints above narrow down where. Sweeps the full 0-63
   * range, ~300ms per step (~19s total): if the test pattern becomes visible at any point,
   * note the value -- this comes back out in favor of a hardcoded CONTRAST_DEFAULT fix. */
  for (int ev = 0; ev <= 63; ev++) {
    display_set_contrast((uint8_t)ev);
    delay_ms(300);
  }
  checkpoint_buzz(4); /* the whole contrast sweep loop completed without hanging */

  /* Unambiguous one-shot SysTick/clock check: see file comment above. */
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
