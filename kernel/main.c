/*
 * Bok OS entry point.
 *
 * Milestone 1: clock bring-up (HSE->PLL->64MHz), then toggle the vibration motor GPIO
 * (PA8, confirmed against the official firmware's pin map -- see docs/HARDWARE.md) once
 * a second. This is the project's "blinky": the first thing that should be observably
 * true on real hardware -- on a multimeter, or just felt -- once this is flashed.
 */

#include "gpio.h"
#include "systick.h"

void clock_init(void);

static const GpioPin VIBRO = {GPIOA, 8};

int main(void) {
  clock_init();
  systick_init();
  gpio_init_output(&VIBRO);

  for (;;) {
    gpio_toggle(&VIBRO);
    delay_ms(1000);
  }
}
