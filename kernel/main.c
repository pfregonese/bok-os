/*
 * Bok OS entry point.
 *
 * Milestones 1 and 2 (clock, GPIO, SysTick, buttons, UART, display, font) are all
 * confirmed on real hardware -- see docs/ROADMAP.md. This file now also demos
 * Milestone 3's scheduler (kernel/task.c): two tasks, running concurrently, proving both
 * halves the roadmap asked for in one demo rather than two:
 *
 *   - task_vibro_pulse: pulses the vibration motor on/off every 500ms, and explicitly
 *     calls yield() while waiting -- this is the cooperative primitive actually being
 *     used, not just present in the code.
 *   - task_screen_counter: redraws an incrementing counter on the display roughly 10x/sec,
 *     and deliberately never calls yield() at all -- a tight poll loop that never
 *     voluntarily gives up the CPU.
 *
 * With preemption enabled (scheduler_enable_preemption(), called below), both keep
 * running: the vibro motor keeps pulsing on schedule even though task_screen_counter
 * never yields, because SysTick forces a switch regardless. That's the actual proof --
 * if preemption were disabled, task_screen_counter's tight loop would starve
 * task_vibro_pulse completely, since nothing would ever force a switch away from it.
 *
 * Buttons aren't polled in this demo -- already proven working in Milestone 2; no need
 * to re-prove it here. scheduler_start() never returns, so main()'s own boot-time work
 * (clock/display/splash/boot-buzz check) all happens before it, same as every milestone
 * so far, and then control permanently passes to the two tasks.
 */

#include "display.h"
#include "font.h"
#include "gpio.h"
#include "heap.h"
#include "systick.h"
#include "task.h"
#include "usart.h"

void clock_init(void);

static const GpioPin VIBRO = {GPIOA, 8};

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

static void u32_to_str(uint32_t v, char *buf) {
  char tmp[10];
  int i = 0;
  if (v == 0) {
    buf[0] = '0';
    buf[1] = '\0';
    return;
  }
  while (v > 0) {
    tmp[i++] = (char)('0' + (v % 10));
    v /= 10;
  }
  int j = 0;
  while (i > 0) {
    buf[j++] = tmp[--i];
  }
  buf[j] = '\0';
}

static void task_vibro_pulse(void) {
  for (;;) {
    gpio_set(&VIBRO);
    uint32_t start = systick_millis();
    while (systick_millis() - start < 500) {
      yield();
    }

    gpio_clear(&VIBRO);
    start = systick_millis();
    while (systick_millis() - start < 500) {
      yield();
    }
  }
}

static void task_screen_counter(void) {
  uint32_t counter = 0;
  uint32_t last_draw = systick_millis();

  for (;;) {
    uint32_t now = systick_millis();
    if (now - last_draw >= 100) {
      last_draw = now;
      char buf[10];
      u32_to_str(counter, buf);
      display_fill_rect(2, 50, 60, 9, false);
      font_draw_text(2, 50, buf, 1);
      display_flush();
      counter++;
    }
    /* Deliberately no yield() here -- see file header. */
  }
}

int main(void) {
  clock_init();
  systick_init();
  usart1_init();
  gpio_init_output(&VIBRO);
  display_init();
  heap_init();

  usart1_puts("Bok OS: boot chain + clock + UART + display + heap up.\r\n");

  draw_boot_splash();

  /* Boot-time SysTick/clock check, same as Milestone 1/2 -- buzzes ~2 real seconds. */
  gpio_set(&VIBRO);
  delay_ms(2000);
  gpio_clear(&VIBRO);

  task_create(task_vibro_pulse, 512);
  task_create(task_screen_counter, 512);
  scheduler_enable_preemption();
  scheduler_start();

  for (;;) {
  } /* unreachable -- scheduler_start() never returns */
}
