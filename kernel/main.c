/*
 * TEMPORARY minimal diagnostic build -- not the real main(). Display/checkpoint code
 * (kernel/display.c, kernel/spi.c) is still in the repo and still compiled, just not
 * called from here, to isolate one question: does the previously-proven clock+SysTick+
 * GPIO+vibro behavior still work cleanly now that the larger display/spi object files are
 * linked into the binary, even though nothing calls into them? If this ALSO buzzes
 * nonstop instead of a single clean 5s pulse, the regression is something about the build
 * itself (link layout, memory, something more fundamental) rather than a bug in the
 * display driver's own logic -- a different, more important thing to know than anything
 * the display code's internals could tell us right now.
 */

#include "gpio.h"
#include "systick.h"

void clock_init(void);

static const GpioPin VIBRO = {GPIOA, 8};

int main(void) {
  clock_init();
  systick_init();
  gpio_init_output(&VIBRO);

  gpio_set(&VIBRO);
  delay_ms(5000);
  gpio_clear(&VIBRO);

  for (;;) {
  }
}
