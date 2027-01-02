/*
 * Bok OS entry point: bring up the hardware, check it, play the boot animation, then hand
 * over to two tasks:
 *   - task_gui: everything you see (kernel/ui.c's frame loop and the apps). The only task
 *     that touches SPI, I2C or the SD card, so none of those need locks.
 *   - task_service: scans the buttons, times the vibration motor and plays tunes, so input
 *     and feedback stay crisp however long a frame takes to draw.
 */

#include "apps.h"
#include "buttons.h"
#include "cc1101.h"
#include "display.h"
#include "heap.h"
#include "i2c.h"
#include "input.h"
#include "ir.h"
#include "light.h"
#include "log.h"
#include "nfc.h"
#include "notify.h"
#include "settings.h"
#include "shell.h"
#include "storage.h"
#include "sys.h"
#include "systick.h"
#include "task.h"
#include "usart.h"
#include "usb.h"

void clock_init(void);

static void task_service(void) {
  uint32_t next_scan = 0;
  for (;;) {
    uint32_t now = systick_millis();
    if ((int32_t)(now - next_scan) >= 0) {
      next_scan = now + 5U;
      input_scan();
    }
    notify_service();
    yield(); /* nothing else to do: give the rest of this time slice to the GUI */
  }
}

static void task_gui(void) {
  bool healthy = false;
  sys_watchdog_start();
  boot_animation(); /* in this task, so the other one can play its sound and vibration */
  nav_push(&HOME_SCREEN);
  if (settings.lock == LockPin) {
    ui_lock();
  }
  log_line("ready");
  for (;;) {
    nav_frame();
    shell_poll();
    if (!healthy && systick_millis() > 15000U) {
      healthy = true;
      sys_mark_healthy();
    }
  }
}

/* Reads each radio's ID register: a real round trip to the chip. Also leaves both chip
 * selects high, which they must be before anything else uses their shared bus. */
static void check_radios(void) {
  nfc_init();
  cc1101_init();
  cc1101_reset();
  uint8_t id;
  log_line(cc1101_read_part_info(NULL, NULL) ? "CC1101 ok" : "CC1101 not responding");
  cc1101_sleep();
  nfc_init();
  nfc_reset();
  log_line(nfc_read_ic_identity(&id) ? "NFC ok" : "NFC not responding");
}

int main(void) {
  clock_init();
  systick_init();
  buttons_init();
  delay_ms(5); /* let the pull-ups settle */
  if (button_pressed(ButtonLeft)) {
    sys_enter_update_mode(); /* hold Left while starting: a way in if the GUI ever breaks */
  }
  usart1_init();
  log_line("Bok OS");
  notify_init();
  display_init();
  display_flush(canvas_buffer());
  i2c_init();
  light_init();
  heap_init();

  settings_load();
  settings_apply();
  light_backlight((uint8_t)(settings.brightness * 255 / 10));
  check_radios();
  ir_init();
  log_line(storage_state() == StorageReady ? "card ready" : "no card");
  usb_init();

  task_create(task_service, 1024);
  task_create(task_gui, 8192); /* FatFs is the deepest caller; see docs/TOOLCHAIN.md */
  scheduler_enable_preemption();
  scheduler_start();
  return 0; /* never reached */
}
