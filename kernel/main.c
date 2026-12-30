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
 * Not yet independently confirmed: SysTick's exact frequency. Button response is instant
 * regardless of clock accuracy, so the button test alone doesn't prove the 64MHz assumption
 * clock_init() and SysTick_Config() are both built on is actually correct -- a UART
 * heartbeat would prove it, but needs a USB-serial adapter wired to PB6/PB7 that isn't in
 * hand. Pressing a button always wins immediately either way (no need to wait out a pulse
 * to get the button-feedback behavior back):
 *   - idle: vibro pulses on/off once a second, timed off systick_millis() -- the thing to
 *     time against a stopwatch. Each buzz and each pause should last ~1 second. If they
 *     drift noticeably (visibly faster or slower than 1s), clock_init()'s PLL math or
 *     SysTick's reload value upstream is wrong.
 *   - any button held: vibro snaps on immediately, overriding the pulse.
 *   - the '.' over USART1 once a second is the same check, for whenever a serial adapter
 *     is available -- same systick_millis() timing, kept as a second way to confirm it.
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
  uint32_t last_pulse = systick_millis();
  int pulse_on = 0;

  for (;;) {
    if (any_button_pressed()) {
      gpio_set(&VIBRO);
    } else {
      uint32_t now_pulse = systick_millis();
      if ((now_pulse - last_pulse) >= 1000) {
        last_pulse = now_pulse;
        pulse_on = !pulse_on;
      }
      if (pulse_on) {
        gpio_set(&VIBRO);
      } else {
        gpio_clear(&VIBRO);
      }
    }

    uint32_t now = systick_millis();
    if ((now - last_heartbeat) >= 1000) {
      last_heartbeat = now;
      usart1_putc('.');
    }
  }
}
