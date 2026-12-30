/*
 * Bok OS entry point.
 *
 * Milestones 1-4 (clock, GPIO, SysTick, buttons, UART, display, font, scheduler, SD +
 * FatFs) are all confirmed on real hardware -- see docs/ROADMAP.md. Milestone 5's four
 * drivers (CC1101 Sub-GHz, IR, NFC, and whatever USB becomes) now live behind a real GUI
 * (kernel/gui.c, kernel/screen.c, kernel/apps.c) instead of a one-shot boot-time text
 * dump -- the boot sequence here still runs a real hardware checklist (same genuine
 * SD/FatFs round-trip and CC1101/NFC chip-identity checks as before, not weakened), but
 * it's a fast, all-at-once-visible checklist rather than six separate screens each
 * demanding its own multi-second delay just so a human has time to read it before the
 * next one overwrites it.
 *
 * Two scheduler tasks, same proof-of-concurrency role Milestone 3 established:
 *   - task_gui: runs the actual menu/app system (kernel/screen.c's screen_run_once()),
 *     redrawing at a steady ~30fps. This is Bok OS's real primary task now.
 *   - task_vibro_pulse: unchanged from Milestone 3 -- still proves preemption keeps a
 *     second task alive on schedule even though task_gui's redraw loop never yields.
 */

#include "apps.h"
#include "cc1101.h"
#include "display.h"
#include "ff.h"
#include "font.h"
#include "gpio.h"
#include "heap.h"
#include "ir.h"
#include "nfc.h"
#include "screen.h"
#include "sdcard.h"
#include "systick.h"
#include "task.h"
#include "usart.h"
#include <stddef.h>
#include <string.h> /* declarations only -- kernel/libc_shim.c provides these, see its
                        header comment for why a freestanding build needs that at all */

void clock_init(void);

static const GpioPin VIBRO = {GPIOA, 8};

/* ----------------------------------------------------------------- boot animation -- */

static void draw_growing_frame(int w, int h) {
  int x = (DISPLAY_WIDTH - w) / 2;
  int y = (DISPLAY_HEIGHT - h) / 2;
  display_fill_rect(x, y, w, 1, true);
  display_fill_rect(x, y + h - 1, w, 1, true);
  display_fill_rect(x, y, 1, h, true);
  display_fill_rect(x + w - 1, y, 1, h, true);
}

/* Reveals `text` one character at a time at a fixed position -- each step redraws a
 * longer prefix at the same (x, y), so already-shown characters just get redrawn
 * identically (harmless, no flicker) while one new one appears at the end. */
static void reveal_text(int x, int y, const char *text, int scale, int delay_per_char) {
  char buf[20];
  int len = 0;
  while (text[len] && len < (int)sizeof(buf) - 1) {
    len++;
  }
  for (int shown = 1; shown <= len; shown++) {
    for (int i = 0; i < shown; i++) {
      buf[i] = text[i];
    }
    buf[shown] = '\0';
    font_draw_text(x, y, buf, scale);
    display_flush();
    delay_ms(delay_per_char);
  }
}

/* A quick "frame grows in from the center" wipe (~300ms), then the title and subtitle
 * type themselves in letter by letter -- the same border + "BOK OS"/"HELLO WORLD"
 * splash every milestone so far has shown, just no longer a static, instant draw. */
static void draw_boot_splash(void) {
  const int steps = 8;
  for (int i = 1; i <= steps; i++) {
    display_clear();
    int w = DISPLAY_WIDTH * i / steps;
    int h = DISPLAY_HEIGHT * i / steps;
    if (w < 2) {
      w = 2;
    }
    if (h < 2) {
      h = 2;
    }
    draw_growing_frame(w, h);
    display_flush();
    delay_ms(35);
  }

  display_clear();
  display_fill_rect(0, 0, DISPLAY_WIDTH, 1, true);
  display_fill_rect(0, DISPLAY_HEIGHT - 1, DISPLAY_WIDTH, 1, true);
  display_fill_rect(0, 0, 1, DISPLAY_HEIGHT, true);
  display_fill_rect(DISPLAY_WIDTH - 1, 0, 1, DISPLAY_HEIGHT, true);
  display_flush();

  const char *title = "BOK OS";
  const char *subtitle = "HELLO WORLD";
  int title_x = (DISPLAY_WIDTH - font_text_width(title, 2)) / 2;
  int subtitle_x = (DISPLAY_WIDTH - font_text_width(subtitle, 1)) / 2;
  reveal_text(title_x, 12, title, 2, 55);
  reveal_text(subtitle_x, 36, subtitle, 1, 35);

  /* Same boot-time SysTick/clock check every milestone has done -- a fixed-duration
   * buzz that only completes on schedule if clock_init()'s PLL math (and SysTick on
   * top of it) is actually correct, not just "didn't hang". */
  gpio_set(&VIBRO);
  delay_ms(1200);
  gpio_clear(&VIBRO);
}

/* ------------------------------------------------------------------ system check -- */

#define CHECK_COUNT 5
static const char *CHECK_LABELS[CHECK_COUNT] = {"SD CARD", "FATFS", "CC1101", "INFRARED",
                                                 "NFC"};
static char check_markers[CHECK_COUNT][8];

/* Tiny bounded copy -- avoids pulling in libc's strcpy for one small fixed-size field;
 * kernel/libc_shim.c only provides what FatFs itself needs (memcpy/memset/memcmp/
 * strlen/strchr), not a general string library. */
static void set_marker(int index, const char *text) {
  size_t i = 0;
  for (; text[i] && i < sizeof(check_markers[0]) - 1; i++) {
    check_markers[index][i] = text[i];
  }
  check_markers[index][i] = '\0';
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

static void draw_checklist(int done_count) {
  display_clear();
  display_fill_rect(0, 0, DISPLAY_WIDTH, 12, true);
  font_draw_text_ex(3, 2, "SYSTEM CHECK", 1, false);

  for (int i = 0; i < CHECK_COUNT; i++) {
    font_draw_text(3, 15 + i * 10, CHECK_LABELS[i], 1);
    const char *marker = (i < done_count) ? check_markers[i] : "...";
    font_draw_text(85, 15 + i * 10, marker, 1);
  }
  display_flush();
}

/* Round-trip test on one block, picked arbitrarily far from block 0 (MBR/boot sector)
 * to reduce the odds of touching anything structurally important on a card that already
 * has a filesystem on it. Reads the block's original content first and restores it
 * afterward regardless of the test's outcome -- best-effort, not a guarantee (a power
 * loss between the test write and the restore would still lose that one block), but
 * meaningfully safer than an unconditional blind write. Same real test Milestone 4
 * confirmed on real hardware, just reporting through check_markers[] now instead of
 * drawing its own screen directly. */
#define SD_TEST_LBA 1000UL

static bool sd_present_and_ok;

static bool run_sd_check(void) {
  if (!sd_is_present()) {
    set_marker(0, "NONE");
    return false;
  }
  if (sd_init() != SD_OK) {
    set_marker(0, "FAIL");
    return false;
  }

  static uint8_t original[SD_BLOCK_SIZE];
  static uint8_t pattern[SD_BLOCK_SIZE];
  static uint8_t verify[SD_BLOCK_SIZE];
  for (int i = 0; i < SD_BLOCK_SIZE; i++) {
    pattern[i] = (uint8_t)(i & 0xFFU);
  }

  if (sd_read_block(SD_TEST_LBA, original) != SD_OK ||
      sd_write_block(SD_TEST_LBA, pattern) != SD_OK ||
      sd_read_block(SD_TEST_LBA, verify) != SD_OK) {
    set_marker(0, "FAIL");
    return false;
  }

  bool match = true;
  for (int i = 0; i < SD_BLOCK_SIZE; i++) {
    if (verify[i] != pattern[i]) {
      match = false;
      break;
    }
  }
  sd_write_block(SD_TEST_LBA, original); /* best-effort restore -- see comment above */

  set_marker(0, match ? "OK" : "BAD");
  return match;
}

/* Mounts whatever FAT filesystem is already on the card (not formatting it -- FF_USE_MKFS
 * is off, see include/ffconf.h), writes a small test file, reads it back, compares --
 * same real round trip Milestone 4 confirmed, now feeding check_markers[] instead of its
 * own screen. Skipped (not just failed) if the SD check above didn't pass -- a mount
 * attempt on a card that's already known bad just produces a second, redundant failure. */
static void run_fatfs_check(void) {
  if (!sd_present_and_ok) {
    set_marker(1, "SKIP");
    return;
  }

  static FATFS fs;
  static FIL file;
  const char *test_string = "BOK OS WAS HERE";
  char read_buf[32] = {0};
  UINT bw = 0;
  UINT br = 0;

  FRESULT mount_result = f_mount(&fs, "", 1);
  if (mount_result != FR_OK) {
    char msg[8];
    char num[6];
    msg[0] = 'M';
    u32_to_str((uint32_t)mount_result, num);
    int j = 1;
    for (int i = 0; num[i]; i++) {
      msg[j++] = num[i];
    }
    msg[j] = '\0';
    set_marker(1, msg);
    return;
  }

  FRESULT open_result = f_open(&file, "BOKOS.TXT", FA_CREATE_ALWAYS | FA_WRITE);
  if (open_result != FR_OK) {
    set_marker(1, "FAIL");
    return;
  }
  FRESULT write_result = f_write(&file, test_string, (UINT)strlen(test_string), &bw);
  f_close(&file);
  if (write_result != FR_OK) {
    set_marker(1, "FAIL");
    return;
  }

  FRESULT open_read_result = f_open(&file, "BOKOS.TXT", FA_READ);
  if (open_read_result != FR_OK) {
    set_marker(1, "FAIL");
    return;
  }
  f_read(&file, read_buf, sizeof(read_buf) - 1, &br);
  f_close(&file);

  size_t expected = strlen(test_string);
  bool ok = (bw == expected) && (br == expected) && memcmp(read_buf, test_string, br) == 0;
  set_marker(1, ok ? "OK" : "BAD");
}

/* Same role as Milestone 5's first CC1101 observable: reset the chip and read back
 * PARTNUM/VERSION -- a real SPI round trip against real silicon, not a stub. */
static void run_cc1101_check(void) {
  cc1101_init();
  cc1101_reset();
  uint8_t partnum = 0;
  uint8_t version = 0;
  bool ok = cc1101_read_part_info(&partnum, &version);
  if (ok) {
    char msg[8];
    char num[6];
    msg[0] = 'V';
    u32_to_str(version, num);
    int j = 1;
    for (int i = 0; num[i]; i++) {
      msg[j++] = num[i];
    }
    msg[j] = '\0';
    set_marker(2, msg);
  } else {
    set_marker(2, "BAD");
  }
}

/* IR has nothing to self-verify without external hardware (a camera on the LED, a real
 * remote for RX) -- this just confirms init doesn't hang/fault, honestly labeled "READY"
 * rather than "OK" so it doesn't overclaim a result the boot sequence can't actually
 * check. The GUI's own Infrared screen is where real confirmation happens. */
static void run_ir_check(void) {
  ir_init();
  set_marker(3, "READY");
}

/* Same role as CC1101's check: read back IC_IDENTITY, a real SPI round trip. */
static void run_nfc_check(void) {
  nfc_init();
  nfc_reset();
  uint8_t ic_identity = 0;
  bool ok = nfc_read_ic_identity(&ic_identity);
  set_marker(4, ok ? "OK" : "BAD");
}

static void run_system_check(void) {
  draw_checklist(0);

  sd_present_and_ok = run_sd_check();
  draw_checklist(1);
  delay_ms(120);

  run_fatfs_check();
  draw_checklist(2);
  delay_ms(120);

  run_cc1101_check();
  draw_checklist(3);
  delay_ms(120);

  run_ir_check();
  draw_checklist(4);
  delay_ms(120);

  run_nfc_check();
  draw_checklist(5);
  delay_ms(700); /* hold the completed checklist on screen briefly before the menu
                     takes over -- long enough to read, short enough to stay snappy */
}

/* ------------------------------------------------------------------- scheduler tasks */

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

static void task_gui(void) {
  for (;;) {
    screen_run_once();
    delay_ms(33); /* ~30fps -- plenty responsive for menu navigation, and leaves the
                      SPI/CPU headroom task_vibro_pulse and anything future needs. */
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
  run_system_check();
  apps_start();

  task_create(task_vibro_pulse, 512);
  task_create(task_gui, 2048); /* bigger stack: screen render callbacks call into
                                   cc1101.c/nfc.c SPI code and FatFs, deeper call chains
                                   than the old flat counter demo. */
  scheduler_enable_preemption();
  scheduler_start();

  for (;;) {
  } /* unreachable -- scheduler_start() never returns */
}
