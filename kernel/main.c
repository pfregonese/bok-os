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

#include "cc1101.h"
#include "display.h"
#include "ff.h"
#include "font.h"
#include "gpio.h"
#include "heap.h"
#include "ir.h"
#include "nfc.h"
#include "sdcard.h"
#include "systick.h"
#include "task.h"
#include "usart.h"
#include <stddef.h>
#include <string.h> /* declarations only -- kernel/libc_shim.c provides these, see its
                        header comment for why a freestanding build needs that at all */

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

static void draw_status_line(const char *text) {
  display_fill_rect(0, 50, DISPLAY_WIDTH - 2, 9, false);
  font_draw_text(2, 50, text, 1);
  display_flush();
}

static void i32_to_str(int32_t v, char *buf) {
  if (v < 0) {
    buf[0] = '-';
    u32_to_str((uint32_t)(-v), buf + 1);
  } else {
    u32_to_str((uint32_t)v, buf);
  }
}

/* Round-trip test on one block, picked arbitrarily far from block 0 (MBR/boot sector)
 * to reduce the odds of touching anything structurally important on a card that already
 * has a filesystem on it. Reads the block's original content first and restores it
 * afterward regardless of the test's outcome -- best-effort, not a guarantee (a power
 * loss between the test write and the restore would still lose that one block), but
 * meaningfully safer than an unconditional blind write. */
#define SD_TEST_LBA 1000UL

static void sd_self_test(void) {
  if (!sd_is_present()) {
    draw_status_line("NO SD CARD");
    return;
  }

  if (sd_init() != SD_OK) {
    draw_status_line("SD INIT FAIL");
    return;
  }

  static uint8_t original[SD_BLOCK_SIZE];
  static uint8_t pattern[SD_BLOCK_SIZE];
  static uint8_t verify[SD_BLOCK_SIZE];

  for (int i = 0; i < SD_BLOCK_SIZE; i++) {
    pattern[i] = (uint8_t)(i & 0xFFU);
  }

  if (sd_read_block(SD_TEST_LBA, original) != SD_OK) {
    draw_status_line("SD READ FAIL");
    return;
  }
  if (sd_write_block(SD_TEST_LBA, pattern) != SD_OK) {
    draw_status_line("SD WRITE FAIL");
    return;
  }
  if (sd_read_block(SD_TEST_LBA, verify) != SD_OK) {
    draw_status_line("SD VERIFY FAIL");
    return;
  }

  bool match = true;
  for (int i = 0; i < SD_BLOCK_SIZE; i++) {
    if (verify[i] != pattern[i]) {
      match = false;
      break;
    }
  }

  sd_write_block(SD_TEST_LBA, original); /* best-effort restore -- see comment above */

  draw_status_line(match ? "SD TEST OK" : "SD TEST FAIL");
}

/* Mounts whatever FAT filesystem is already on the card (not formatting it -- FF_USE_MKFS
 * is off, see include/ffconf.h), writes a small test file, reads it back, and compares.
 * Own file, own name ("BOKOS.TXT") -- doesn't touch anything already on the card.
 *
 * Failure messages show the exact numeric FRESULT (vendor/fatfs/source/ff.h), not just
 * "FAIL" -- confirmed on real hardware (2026-12-30) that a plain pass/fail message isn't
 * enough to diagnose from: the raw SD block test passing, and the scheduler/counter
 * demo continuing to run normally afterward, already prove the hardware/SPI layer is
 * solid, so a mount failure specifically points at FatFs's own filesystem-type
 * detection -- most likely FR_NO_FILESYSTEM (13) if the card is formatted exFAT, which
 * include/ffconf.h deliberately doesn't support yet (FF_FS_EXFAT=0). The numeric code
 * confirms which case it actually is instead of guessing. */
static void draw_fresult_fail(const char *prefix, FRESULT code) {
  char msg[16];
  char num[10];
  int j = 0;
  for (int i = 0; prefix[i]; i++) {
    msg[j++] = prefix[i];
  }
  u32_to_str((uint32_t)code, num);
  for (int i = 0; num[i]; i++) {
    msg[j++] = num[i];
  }
  msg[j] = '\0';
  draw_status_line(msg);
}

static void fatfs_self_test(void) {
  static FATFS fs;
  static FIL file;
  const char *test_string = "BOK OS WAS HERE";
  char read_buf[32] = {0};
  UINT bw = 0;
  UINT br = 0;

  FRESULT mount_result = f_mount(&fs, "", 1);
  if (mount_result != FR_OK) {
    draw_fresult_fail("MNT", mount_result);
    return;
  }

  FRESULT open_result = f_open(&file, "BOKOS.TXT", FA_CREATE_ALWAYS | FA_WRITE);
  if (open_result != FR_OK) {
    draw_fresult_fail("OPEN", open_result);
    return;
  }
  FRESULT write_result = f_write(&file, test_string, (UINT)strlen(test_string), &bw);
  f_close(&file);
  if (write_result != FR_OK) {
    /* bw is 0..14 here, not 15 -- was previously indistinguishable from a successful
     * write of corrupted-but-15-bytes data, since nothing checked this return value. */
    draw_fresult_fail("WRIT", write_result);
    return;
  }

  FRESULT open_read_result = f_open(&file, "BOKOS.TXT", FA_READ);
  if (open_read_result != FR_OK) {
    draw_fresult_fail("READ", open_read_result);
    return;
  }
  f_read(&file, read_buf, sizeof(read_buf) - 1, &br);
  f_close(&file);

  size_t expected = strlen(test_string);
  bool counts_match = (bw == expected) && (br == expected);

  if (counts_match && memcmp(read_buf, test_string, br) == 0) {
    draw_status_line("FATFS TEST OK");
  } else if (!counts_match) {
    /* Distinguish "didn't write/read the expected number of bytes" from "wrote and read
     * the right number of bytes, but they're wrong" -- very different bugs, and the
     * plain OK/FAIL message before this couldn't tell them apart. */
    char msg[16];
    char num[10];
    int j = 0;
    msg[j++] = 'W';
    u32_to_str(bw, num);
    for (int i = 0; num[i]; i++) {
      msg[j++] = num[i];
    }
    msg[j++] = 'R';
    u32_to_str(br, num);
    for (int i = 0; num[i]; i++) {
      msg[j++] = num[i];
    }
    msg[j] = '\0';
    draw_status_line(msg);
  } else {
    draw_status_line("FATFS BAD DATA");
  }
}

/* Milestone 5's first observable step: reset the real CC1101 and read its PARTNUM/
 * VERSION status registers back over SPI1. PARTNUM should always read 0x00; VERSION
 * varies by die revision, so it's shown rather than compared -- same "show the real
 * number" discipline Milestone 4 settled on for FRESULT codes, since a plain OK/FAIL
 * here couldn't distinguish "no chip responding" (partnum reads 0xFF, the SPI idle
 * filler byte, if MISO is stuck high / nothing's driving it) from "chip responded with
 * something unexpected". */
static void cc1101_self_test(void) {
  cc1101_init();
  cc1101_reset();

  uint8_t partnum = 0;
  uint8_t version = 0;
  bool ok = cc1101_read_part_info(&partnum, &version);

  char msg[16];
  char num[10];
  int j = 0;
  const char *prefix = ok ? "CC1101 V" : "CC1101 BAD";
  for (int i = 0; prefix[i]; i++) {
    msg[j++] = prefix[i];
  }
  u32_to_str(ok ? version : partnum, num);
  for (int i = 0; num[i]; i++) {
    msg[j++] = num[i];
  }
  msg[j] = '\0';
  draw_status_line(msg);
}

/* Milestone 5's next slice: tune to 433.92MHz (a standard ISM frequency -- FREQ word
 * confirmed against the CC1101 datasheet's formula and the Flipper's real 26MHz CC1101
 * crystal, see docs/HARDWARE.md), enter RX, and read back a real RSSI value in dBm. This
 * is the first time Bok OS does anything actually *radio* -- SPI chatter alone (the
 * PARTNUM/VERSION test above) only proves the bus works, not that the receive chain
 * does. Holding a real 433MHz transmitter (a garage remote, etc.) near the Flipper while
 * this runs and seeing the number jump noticeably less negative is a real, physical
 * confirmation signal, not just "a number appeared". */
static void cc1101_rssi_test(void) {
  cc1101_set_frequency_433_92mhz();
  cc1101_enter_rx();
  delay_ms(10); /* datasheet: "it takes some time... until a valid RSSI value is
                    present" after entering RX -- not quantified exactly, 10ms is
                    generous relative to the ~1ms-scale state-transition times in
                    Table 34, so this isn't a tight race against an undocumented
                    minimum. */

  int dbm = cc1101_read_rssi_dbm();

  char msg[16];
  char num[10];
  int j = 0;
  const char *prefix = "RSSI ";
  for (int i = 0; prefix[i]; i++) {
    msg[j++] = prefix[i];
  }
  i32_to_str((int32_t)dbm, num);
  for (int i = 0; num[i]; i++) {
    msg[j++] = num[i];
  }
  msg[j] = '\0';
  draw_status_line(msg);
}

/* Milestone 5's IR slice: light the real 38kHz carrier for a few seconds (confirmable
 * with a phone camera -- most phone camera sensors, unlike the human eye, pick up near-
 * IR as a faint white/purple glow, the same trick people use to check a TV remote), then
 * spend a short window counting how many times the receiver's demodulated output toggles
 * -- idle ambient IR should show a small/zero count; holding a real remote nearby and
 * pressing a button should make it jump noticeably, the same "a real changing number, not
 * a fixed pass/fail" discipline the RSSI test above uses. */
static void ir_self_test(void) {
  ir_init();

  ir_tx_set_enabled(true);
  delay_ms(3000);
  ir_tx_set_enabled(false);

  bool last = ir_rx_read();
  uint32_t edges = 0;
  uint32_t start = systick_millis();
  while (systick_millis() - start < 2000) {
    bool cur = ir_rx_read();
    if (cur != last) {
      edges++;
      last = cur;
    }
  }

  char msg[16];
  char num[10];
  int j = 0;
  const char *prefix = "IR EDGES ";
  for (int i = 0; prefix[i]; i++) {
    msg[j++] = prefix[i];
  }
  u32_to_str(edges, num);
  for (int i = 0; num[i]; i++) {
    msg[j++] = num[i];
  }
  msg[j] = '\0';
  draw_status_line(msg);
}

/* Milestone 5's NFC first slice -- same role as CC1101's PARTNUM/VERSION test and IR's
 * edge count: just confirm the chip itself responds correctly over SPI before building
 * any of the (much harder) ISO14443-A anticollision/select logic on top. */
static void nfc_self_test(void) {
  nfc_init();
  nfc_reset();

  uint8_t ic_identity = 0;
  bool ok = nfc_read_ic_identity(&ic_identity);

  char msg[16];
  char num[10];
  int j = 0;
  const char *prefix = ok ? "NFC ID " : "NFC BAD ";
  for (int i = 0; prefix[i]; i++) {
    msg[j++] = prefix[i];
  }
  u32_to_str(ic_identity, num);
  for (int i = 0; num[i]; i++) {
    msg[j++] = num[i];
  }
  msg[j] = '\0';
  draw_status_line(msg);
}

/* Milestone 5's NFC second slice: turn on a real RF field in ISO14443A reader mode and
 * send a real REQA, using the chip's own built-in direct commands rather than hand-built
 * short frames. No antenna/TX-driver calibration is done yet (see include/nfc.h), so this
 * may need a tag held very close to actually respond -- a real limitation, not hidden. */
static void nfc_tag_poll_test(void) {
  if (!nfc_field_on_iso14443a()) {
    draw_status_line("NFC OSC FAIL");
    return;
  }

  uint8_t atqa[8];
  uint8_t len = 0;
  bool found = nfc_poll_for_tag(atqa, &len);

  if (!found) {
    draw_status_line("NFC NO TAG");
    return;
  }

  char msg[16];
  char num[10];
  int j = 0;
  const char *prefix = "ATQA ";
  for (int i = 0; prefix[i]; i++) {
    msg[j++] = prefix[i];
  }
  u32_to_str(atqa[0], num);
  for (int i = 0; num[i]; i++) {
    msg[j++] = num[i];
  }
  msg[j] = '\0';
  draw_status_line(msg);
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

  sd_self_test();
  delay_ms(3000); /* readable before fatfs_self_test() overwrites the same screen row */

  fatfs_self_test();
  delay_ms(3000);

  cc1101_self_test();
  delay_ms(3000);

  cc1101_rssi_test();
  delay_ms(3000);

  ir_self_test();
  delay_ms(3000);

  nfc_self_test();
  delay_ms(3000);

  nfc_tag_poll_test();
  /* task_screen_counter (below) redraws this same screen row once the scheduler starts --
   * pause here so the NFC tag-poll result is actually readable before that happens. */
  delay_ms(3000);

  task_create(task_vibro_pulse, 512);
  task_create(task_screen_counter, 512);
  scheduler_enable_preemption();
  scheduler_start();

  for (;;) {
  } /* unreachable -- scheduler_start() never returns */
}
