/*
 * ST7567 driver (128x64, 1.4" -- confirmed in docs/HARDWARE.md), SPI2 bus.
 *
 * The init sequence, reset timing, SPI mode, and clock speed below were all confirmed
 * against the official firmware's own display bring-up code (lib/u8g2/u8g2_glue.c,
 * u8x8_display.c) -- read as a reference for hardware facts (what this specific chip and
 * physical glass actually need), not for driver logic; the code itself is original. Two
 * details that weren't obvious from a generic ST7567 datasheet and would have been easy
 * to get wrong by guessing:
 *   - the regulation-ratio/contrast pair is glass-specific, calibrated per hardware
 *     revision (the official firmware branches on a hardware-version read we don't have:
 *     CONTRAST_MGG=28/RR=6 vs CONTRAST_ERC=32/RR=5). Using the ERC pair as a fixed
 *     starting point -- close either way, SET_EV is cheap to retune live if the picture
 *     looks too light or dark.
 *   - the init command sequence alone leaves the display powered but OFF. Actually turning
 *     it on is a separate pair of commands (ALL_PIXEL_ON normal + ON_OFF|1), sent via what
 *     the reference calls "power save off" -- easy to miss if you stop at the datasheet's
 *     generic init table and never noticed the display stays blank without it.
 *
 * Framebuffer layout: 8 pages of 128 bytes, one byte per column per page, bit 0 = top row
 * of that page's 8 pixels -- the standard orientation for this controller family.
 */

#include "display.h"
#include "gpio.h"
#include "spi.h"
#include "systick.h"

#define CMD_ON_OFF 0xAEU            /* |1 = display on */
#define CMD_SET_START_LINE 0x40U    /* |0-63 */
#define CMD_SET_PAGE 0xB0U          /* |0-8 */
#define CMD_SET_COL_MSB 0x10U       /* |0-15 */
#define CMD_SET_COL_LSB 0x00U       /* |0-15 */
#define CMD_SEG_DIRECTION 0xA0U     /* |0/1 */
#define CMD_ALL_PIXEL_ON 0xA4U      /* |0/1 */
#define CMD_BIAS_SELECT 0xA2U       /* |0 = 1/9 bias */
#define CMD_RESET 0xE2U
#define CMD_COM_DIRECTION 0xC0U     /* |0x08 = reversed */
#define CMD_POWER_CONTROL 0x28U     /* |0b111 = booster+regulator+follower on */
#define CMD_REGULATION_RATIO 0x20U  /* |0-7 */
#define CMD_SET_EV 0x81U            /* followed by one contrast byte, 0-63 */

#define CONTRAST_DEFAULT 32U
#define REGULATION_RATIO_DEFAULT 5U

#define PAGE_COUNT 8
#define BYTES_PER_PAGE DISPLAY_WIDTH

static const GpioPin DISPLAY_CS = {GPIOC, 11};
static const GpioPin DISPLAY_DC = {GPIOB, 1};
static const GpioPin DISPLAY_RST = {GPIOB, 0};

static uint8_t fb[PAGE_COUNT][BYTES_PER_PAGE];

static void cs_select(void) {
  gpio_clear(&DISPLAY_CS);
}

static void cs_deselect(void) {
  gpio_set(&DISPLAY_CS);
}

static void send_cmd(uint8_t c) {
  gpio_clear(&DISPLAY_DC);
  spi2_write(&c, 1);
}

static void send_cmd_arg(uint8_t c, uint8_t arg) {
  uint8_t buf[2] = {c, arg};
  gpio_clear(&DISPLAY_DC);
  spi2_write(buf, 2);
}

static void send_data(const uint8_t *buf, size_t len) {
  gpio_set(&DISPLAY_DC);
  spi2_write(buf, len);
}

void display_init(void) {
  spi2_init();
  gpio_init_output(&DISPLAY_CS);
  gpio_init_output(&DISPLAY_DC);
  gpio_init_output(&DISPLAY_RST);

  cs_deselect();

  /* Reset pulse: active-low, 1ms phases (confirmed timing). */
  gpio_set(&DISPLAY_RST);
  delay_ms(1);
  gpio_clear(&DISPLAY_RST);
  delay_ms(1);
  gpio_set(&DISPLAY_RST);
  delay_ms(1);

  /* This bus is shared with the SD card, which runs at a different speed (2MHz during
   * its own init, 16MHz after -- see kernel/sdcard.c) and leaves the bus set to whichever
   * it used last. Asserting our own speed explicitly here, rather than trusting whatever
   * the previous user left behind, is what actually makes that sharing safe. */
  spi2_set_baud_div(SPI2_BR_DIV16);

  cs_select();
  send_cmd(CMD_RESET);
  send_cmd(CMD_BIAS_SELECT);                    /* 1/9 bias */
  send_cmd(CMD_SEG_DIRECTION);                  /* normal */
  send_cmd(CMD_COM_DIRECTION | 0x08U);          /* reversed */
  send_cmd(CMD_SET_START_LINE);                 /* line 0 */
  send_cmd(CMD_REGULATION_RATIO | REGULATION_RATIO_DEFAULT);
  send_cmd_arg(CMD_SET_EV, CONTRAST_DEFAULT);
  send_cmd(CMD_POWER_CONTROL | 0x07U);          /* booster + regulator + follower */
  send_cmd(CMD_ALL_PIXEL_ON);                   /* normal mode, not all-on test */
  send_cmd(CMD_ON_OFF | 0x01U);                 /* display on -- easy to miss */
  cs_deselect();

  display_clear();
}

void display_clear(void) {
  for (int page = 0; page < PAGE_COUNT; page++) {
    for (int col = 0; col < BYTES_PER_PAGE; col++) {
      fb[page][col] = 0;
    }
  }
}

void display_set_pixel(int x, int y, bool on) {
  if (x < 0 || x >= DISPLAY_WIDTH || y < 0 || y >= DISPLAY_HEIGHT) {
    return;
  }
  int page = y / 8;
  int bit = y % 8;
  if (on) {
    fb[page][x] |= (uint8_t)(1U << bit);
  } else {
    fb[page][x] &= (uint8_t)~(1U << bit);
  }
}

void display_fill_rect(int x, int y, int w, int h, bool on) {
  for (int row = y; row < y + h; row++) {
    for (int col = x; col < x + w; col++) {
      display_set_pixel(col, row, on);
    }
  }
}

void display_set_contrast(uint8_t level) {
  spi2_set_baud_div(SPI2_BR_DIV16); /* see display_init()'s comment -- shared bus */
  cs_select();
  send_cmd_arg(CMD_SET_EV, (uint8_t)(level & 0x3FU));
  cs_deselect();
}

void display_flush(void) {
  spi2_set_baud_div(SPI2_BR_DIV16); /* see display_init()'s comment -- shared bus */
  for (int page = 0; page < PAGE_COUNT; page++) {
    cs_select();
    send_cmd((uint8_t)(CMD_SET_PAGE | page));
    send_cmd(CMD_SET_COL_MSB);
    send_cmd(CMD_SET_COL_LSB);
    send_data(fb[page], BYTES_PER_PAGE);
    cs_deselect();
  }
}
