/*
 * Bok OS entry point.
 *
 * Milestone 1 (clock, GPIO, SysTick) plus a first slice of Milestone 2 (buttons, debug
 * UART) -- display is still the big remaining Milestone 2 item. Two things run at once,
 * neither blocking the other:
 *   - buttons mirrored onto the vibration motor, immediately (press = buzz, release =
 *     stop) -- confirms button GPIOs and the motor output in a way you can feel.
 *   - a '.' sent over USART1 once a second, timed off systick_millis() rather than
 *     delay_ms() so it can't stall button responsiveness -- confirms SysTick is actually
 *     ticking at the rate clock_init()'s 64MHz assumption says it should. Time it against
 *     a stopwatch: if the dots drift from 1/sec, something in the clock or SysTick math
 *     upstream is wrong.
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
