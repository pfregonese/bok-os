/*
 * The actual Bok OS GUI: a main menu plus one screen per driver milestone, each turning
 * what used to be a one-shot boot-time self-test into a real, live, interactive app --
 * the Sub-GHz screen shows RSSI updating in real time, not a single snapshot; the IR
 * screen shows a live edges/sec rate and lets OK fire a real blast on demand; the NFC
 * screen lets OK trigger a real scan as many times as wanted, not just once at boot.
 */

#include "apps.h"
#include "cc1101.h"
#include "display.h"
#include "ff.h"
#include "font.h"
#include "gpio.h"
#include "gui.h"
#include "icons.h"
#include "ir.h"
#include "nfc.h"
#include "screen.h"
#include "sdcard.h"
#include "systick.h"
#include <stddef.h>
#include <stdint.h>

static const GpioPin VIBRO = {GPIOA, 8};

static void haptic_click(void) {
  gpio_set(&VIBRO);
  delay_ms(15);
  gpio_clear(&VIBRO);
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

static void i32_to_str(int32_t v, char *buf) {
  if (v < 0) {
    buf[0] = '-';
    u32_to_str((uint32_t)(-v), buf + 1);
  } else {
    u32_to_str((uint32_t)v, buf);
  }
}

static void append(char *dst, int *j, const char *s) {
  for (int i = 0; s[i]; i++) {
    dst[(*j)++] = s[i];
  }
}

/* Shared app-screen title bar: same dark bar + light text every app uses, plus its
 * menu icon mirrored at the top-right -- a small, deliberate thread tying the live app
 * screens visually back to the menu row they were launched from, not six screens that
 * each happen to look vaguely similar. */
static void draw_title_bar(const char *title, const Icon *icon) {
  display_fill_rect(0, 0, DISPLAY_WIDTH, 12, true);
  font_draw_text_ex(3, 2, title, 1, false);
  icon_draw(DISPLAY_WIDTH - 3 - ICON_SIZE, 2, icon, 1, false);
}

/* ---------------------------------------------------------------- Sub-GHz screen -- */

static void subghz_on_enter(void) {
  cc1101_init();
  cc1101_reset();
  cc1101_set_frequency_433_92mhz();
  cc1101_enter_rx();
}

static void subghz_render(void) {
  display_clear();
  draw_title_bar("SUB-GHZ 433.92", &ICON_SUBGHZ);

  int dbm = cc1101_read_rssi_dbm();

  char msg[32];
  int j = 0;
  append(msg, &j, "RSSI ");
  char num[12];
  i32_to_str((int32_t)dbm, num);
  append(msg, &j, num);
  msg[j] = '\0';
  font_draw_text(3, 20, msg, 2);

  /* Signal bar: -120dBm (empty) .. -40dBm (full), clamped -- a quiet room's noise
   * floor sits near the empty end, a transmitter held close pushes it toward full. */
  int clamped = dbm;
  if (clamped < -120) {
    clamped = -120;
  }
  if (clamped > -40) {
    clamped = -40;
  }
  int bar_w = (clamped + 120) * 120 / 80;
  display_fill_rect(3, 38, 120, 1, true);
  display_fill_rect(3, 39, 120, 8, false);
  display_fill_rect(3, 39, bar_w, 8, true);
  display_fill_rect(3, 47, 120, 1, true);

  font_draw_text(3, 54, "BACK=EXIT", 1);
  display_flush();
}

static void subghz_on_button(Button button) {
  if (button == ButtonBack) {
    screen_pop();
  }
}

static const Screen SUBGHZ_SCREEN = {subghz_on_enter, subghz_render, subghz_on_button};

/* -------------------------------------------------------------------- IR screen -- */

static uint32_t ir_window_start;
static uint32_t ir_edges_this_window;
static uint32_t ir_edges_per_sec;
static bool ir_last_level;

static void ir_on_enter(void) {
  ir_init();
  ir_last_level = ir_rx_read();
  ir_edges_this_window = 0;
  ir_edges_per_sec = 0;
  ir_window_start = systick_millis();
}

static void ir_render(void) {
  bool cur = ir_rx_read();
  if (cur != ir_last_level) {
    ir_edges_this_window++;
    ir_last_level = cur;
  }
  uint32_t now = systick_millis();
  if (now - ir_window_start >= 1000) {
    ir_edges_per_sec = ir_edges_this_window;
    ir_edges_this_window = 0;
    ir_window_start = now;
  }

  display_clear();
  draw_title_bar("INFRARED", &ICON_IR);

  char msg[32];
  int j = 0;
  append(msg, &j, "EDGES/S ");
  char num[12];
  u32_to_str(ir_edges_per_sec, num);
  append(msg, &j, num);
  msg[j] = '\0';
  font_draw_text(3, 24, msg, 1);

  font_draw_text(3, 40, "OK=BLAST 38KHZ", 1);
  font_draw_text(3, 54, "BACK=EXIT", 1);
  display_flush();
}

static void ir_on_button(Button button) {
  if (button == ButtonOk) {
    haptic_click();
    ir_tx_set_enabled(true);
    delay_ms(500);
    ir_tx_set_enabled(false);
  } else if (button == ButtonBack) {
    screen_pop();
  }
}

static const Screen IR_SCREEN = {ir_on_enter, ir_render, ir_on_button};

/* ------------------------------------------------------------------- NFC screen -- */

static bool nfc_field_ready;
static char nfc_result[16];

static void nfc_on_enter(void) {
  nfc_init();
  nfc_reset();
  nfc_field_ready = false;
  nfc_result[0] = '\0';
}

static void nfc_render(void) {
  display_clear();
  draw_title_bar("NFC", &ICON_NFC);

  if (nfc_result[0]) {
    font_draw_text(3, 24, nfc_result, 1);
  } else {
    font_draw_text(3, 24, "PRESS OK TO SCAN", 1);
  }

  font_draw_text(3, 40, "OK=SCAN", 1);
  font_draw_text(3, 54, "BACK=EXIT", 1);
  display_flush();
}

static void nfc_on_button(Button button) {
  if (button == ButtonOk) {
    haptic_click();
    if (!nfc_field_ready) {
      nfc_field_ready = nfc_field_on_iso14443a();
      if (!nfc_field_ready) {
        int j = 0;
        append(nfc_result, &j, "OSC FAIL");
        nfc_result[j] = '\0';
        return;
      }
    }
    uint8_t atqa[8];
    uint8_t len = 0;
    bool found = nfc_poll_for_tag(atqa, &len);
    int j = 0;
    if (found) {
      append(nfc_result, &j, "ATQA ");
      char num[12];
      u32_to_str(atqa[0], num);
      append(nfc_result, &j, num);
    } else {
      append(nfc_result, &j, "NO TAG");
    }
    nfc_result[j] = '\0';
  } else if (button == ButtonBack) {
    screen_pop();
  }
}

static const Screen NFC_SCREEN = {nfc_on_enter, nfc_render, nfc_on_button};

/* ------------------------------------------------------------------ Files screen -- */

/* Real root-directory listing, not a stub -- FatFs f_opendir()/f_readdir() against
 * whatever filesystem is actually on the card. Uses the same scrollable Menu widget
 * the main menu does (reusing menu_move()/menu_draw() rather than the fixed
 * first-N-entries static list this screen started as), so a card with more files than
 * fit on screen is genuinely browsable, not silently truncated. */
#define FILES_MAX 16
#define FILES_NAME_LEN 20

static char file_names[FILES_MAX][FILES_NAME_LEN + 1];
static MenuItem file_items[FILES_MAX];
static Menu files_menu;
static int file_count;
static bool sd_ok;
static FRESULT files_mount_result;

static void files_on_enter(void) {
  sd_ok = false;
  file_count = 0;

  if (!sd_is_present() || sd_init() != SD_OK) {
    return;
  }

  static FATFS fs;
  files_mount_result = f_mount(&fs, "", 1);
  if (files_mount_result != FR_OK) {
    return;
  }
  sd_ok = true;

  DIR dir;
  if (f_opendir(&dir, "") != FR_OK) {
    return;
  }
  while (file_count < FILES_MAX) {
    FILINFO fno;
    if (f_readdir(&dir, &fno) != FR_OK || fno.fname[0] == 0) {
      break;
    }
    int i = 0;
    for (; fno.fname[i] && i < FILES_NAME_LEN; i++) {
      file_names[file_count][i] = fno.fname[i];
    }
    file_names[file_count][i] = '\0';
    file_items[file_count].label = file_names[file_count];
    file_items[file_count].icon = &ICON_FILE_ENTRY;
    file_count++;
  }
  f_closedir(&dir);

  if (file_count > 0) {
    menu_init(&files_menu, "FILES", file_items, file_count);
  }
}

static void files_render(void) {
  if (sd_ok && file_count > 0) {
    menu_draw(&files_menu); /* clears/flushes itself, same as the main menu */
    return;
  }

  display_clear();
  draw_title_bar("FILES", &ICON_FILES);

  if (!sd_is_present()) {
    font_draw_text(3, 24, "NO SD CARD", 1);
  } else if (!sd_ok) {
    char msg[32];
    int j = 0;
    append(msg, &j, "MOUNT FAIL ");
    char num[12];
    u32_to_str((uint32_t)files_mount_result, num);
    append(msg, &j, num);
    msg[j] = '\0';
    font_draw_text(3, 24, msg, 1);
  } else {
    font_draw_text(3, 24, "EMPTY", 1);
  }

  font_draw_text(3, 54, "BACK=EXIT", 1);
  display_flush();
}

static void files_on_button(Button button) {
  if (sd_ok && file_count > 0) {
    if (button == ButtonUp) {
      menu_move(&files_menu, -1);
      return;
    }
    if (button == ButtonDown) {
      menu_move(&files_menu, 1);
      return;
    }
    /* OK (viewing/opening a file) isn't implemented yet -- deliberately a no-op
     * rather than pretending to do something it doesn't. */
  }
  if (button == ButtonBack) {
    screen_pop();
  }
}

static const Screen FILES_SCREEN = {files_on_enter, files_render, files_on_button};

/* --------------------------------------------------------------- Settings screen -- */

#define CONTRAST_DEFAULT_GUESS 32U
#define CONTRAST_STEP 4

static uint8_t settings_contrast = CONTRAST_DEFAULT_GUESS;

static void settings_render(void) {
  display_clear();
  draw_title_bar("SETTINGS", &ICON_SETTINGS);

  char msg[32];
  int j = 0;
  append(msg, &j, "CONTRAST ");
  char num[12];
  u32_to_str(settings_contrast, num);
  append(msg, &j, num);
  msg[j] = '\0';
  font_draw_text(3, 24, msg, 1);

  font_draw_text(3, 40, "L/R=ADJUST", 1);
  font_draw_text(3, 54, "BACK=EXIT", 1);
  display_flush();
}

static void settings_on_button(Button button) {
  if (button == ButtonLeft) {
    if (settings_contrast >= CONTRAST_STEP) {
      settings_contrast -= CONTRAST_STEP;
    } else {
      settings_contrast = 0;
    }
    display_set_contrast(settings_contrast);
  } else if (button == ButtonRight) {
    if (settings_contrast + CONTRAST_STEP <= 63) {
      settings_contrast += CONTRAST_STEP;
    } else {
      settings_contrast = 63;
    }
    display_set_contrast(settings_contrast);
  } else if (button == ButtonBack) {
    screen_pop();
  }
}

static const Screen SETTINGS_SCREEN = {NULL, settings_render, settings_on_button};

/* ------------------------------------------------------------------ About screen -- */

static void about_render(void) {
  display_clear();
  draw_title_bar("ABOUT", &ICON_ABOUT);

  font_draw_text(3, 16, "BOK OS", 2);
  font_draw_text(3, 32, "MILESTONE 5", 1);
  font_draw_text(3, 42, "GITHUB.COM/", 1);
  font_draw_text(3, 50, "PFREGONESE/BOK-OS", 1);

  display_flush();
}

static void about_on_button(Button button) {
  if (button == ButtonBack) {
    screen_pop();
  }
}

static const Screen ABOUT_SCREEN = {NULL, about_render, about_on_button};

/* ------------------------------------------------------------------- Main menu -- */

static const MenuItem MAIN_MENU_ITEMS[] = {
    {"SUB-GHZ", &ICON_SUBGHZ},
    {"INFRARED", &ICON_IR},
    {"NFC", &ICON_NFC},
    {"FILES", &ICON_FILES},
    {"SETTINGS", &ICON_SETTINGS},
    {"ABOUT", &ICON_ABOUT},
};
#define MAIN_MENU_COUNT (sizeof(MAIN_MENU_ITEMS) / sizeof(MAIN_MENU_ITEMS[0]))

static Menu main_menu;
static bool main_menu_initialized;

static void main_menu_on_enter(void) {
  if (!main_menu_initialized) {
    menu_init(&main_menu, "BOK OS", MAIN_MENU_ITEMS, MAIN_MENU_COUNT);
    main_menu_initialized = true;
  }
}

static void main_menu_render(void) {
  menu_draw(&main_menu);
}

static void main_menu_on_button(Button button) {
  switch (button) {
  case ButtonUp:
    menu_move(&main_menu, -1);
    break;
  case ButtonDown:
    menu_move(&main_menu, 1);
    break;
  case ButtonOk:
    haptic_click();
    switch (main_menu.selected) {
    case 0:
      screen_push(&SUBGHZ_SCREEN);
      break;
    case 1:
      screen_push(&IR_SCREEN);
      break;
    case 2:
      screen_push(&NFC_SCREEN);
      break;
    case 3:
      screen_push(&FILES_SCREEN);
      break;
    case 4:
      screen_push(&SETTINGS_SCREEN);
      break;
    case 5:
      screen_push(&ABOUT_SCREEN);
      break;
    default:
      break;
    }
    break;
  default:
    break;
  }
}

static const Screen MAIN_MENU_SCREEN = {main_menu_on_enter, main_menu_render,
                                         main_menu_on_button};

void apps_start(void) {
  screen_push(&MAIN_MENU_SCREEN);
}
