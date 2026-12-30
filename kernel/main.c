/*
 * Bok OS entry point.
 *
 * Milestone 1 (clock, GPIO, SysTick) plus a first slice of Milestone 2 (buttons, debug
 * UART) -- display is still the big remaining Milestone 2 item.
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
#include "gpio.h"
#include "systick.h"
#include "usart.h"

void clock_init(void);

static const GpioPin VIBRO = {GPIOA, 8};

int main(void) {
  clock_init();
  systick_init();
  usart1_init();
  buttons_init();
  gpio_init_output(&VIBRO);

  usart1_puts("Bok OS: boot chain + clock + buttons + UART up.\r\n");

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
