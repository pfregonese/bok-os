/*
 * Commands, one per line. Answers end with a line starting "OK" or "ERR", so a program can
 * tell where they stop.
 *
 *   get <path>               OK <size>, then that many bytes, then CRC <8 hex digits>
 *   put <size> <crc> <path>  READY, then the bytes are expected, one "." back per 4096 of them;
 *                            they replace the old file only if everything arrived intact
 *
 * Anything that touches files or presses buttons is refused while the lock screen is up.
 */
#include "shell.h"
#include "apps.h"
#include "log.h"
#include "rtc.h"
#include "settings.h"
#include "storage.h"
#include "str.h"
#include "sys.h"
#include "systick.h"
#include "usb.h"
#include "display.h"
#include <stddef.h>
#include <string.h>

#ifndef BOKOS_VERSION
#define BOKOS_VERSION "dev"
#endif

#define LINE_MAX 220
#define PATH_MAX 200
#define CHUNK 4096
#define QUIET_MS 4000U /* give up on a transfer when nothing arrives for this long */
#define PART ".part"

static char line[LINE_MAX + 1];
static int line_len;
static bool line_too_long;
static uint8_t chunk[CHUNK];

static void say(const char *s) {
  usb_write(s, (int)strlen(s));
}

static void fail(const char *why) {
  say("ERR ");
  say(why);
  say("\r\n");
}

static uint32_t crc32(uint32_t crc, const uint8_t *p, int n) { /* start with 0 */
  crc = ~crc;
  for (int i = 0; i < n; i++) {
    crc ^= p[i];
    for (int b = 0; b < 8; b++) {
      crc = crc & 1U ? crc >> 1 ^ 0xEDB88320U : crc >> 1;
    }
  }
  return ~crc;
}

/* Numbers from the text; each moves *s past what it read and returns false if there is none. */
static bool read_number(const char **s, uint32_t base, uint32_t *out) {
  uint32_t v = 0;
  int digits = 0;
  while (**s == ' ') {
    (*s)++;
  }
  for (;; (*s)++, digits++) {
    char c = **s;
    uint32_t d = c >= '0' && c <= '9'   ? (uint32_t)(c - '0')
                 : c >= 'a' && c <= 'f' ? (uint32_t)(c - 'a' + 10)
                 : c >= 'A' && c <= 'F' ? (uint32_t)(c - 'A' + 10)
                                        : 99U;
    if (d >= base) {
      break;
    }
    if (v > (0xFFFFFFFFU - d) / base) {
      return false;
    }
    v = v * base + d;
  }
  *out = v;
  return digits > 0;
}

/* "/music/" and "music" mean the same folder; "" is the whole card. */
static bool clean_path(const char *in, char *out) {
  while (*in == ' ' || *in == '/') {
    in++;
  }
  int n = (int)strlen(in);
  while (n && (in[n - 1] == '/' || in[n - 1] == ' ')) {
    n--;
  }
  if (n > PATH_MAX - (int)sizeof PART) {
    return false;
  }
  out[0] = '\0';
  str_add_n(out, in, n);
  return true;
}

/* ---- a plain progress screen: nothing else runs during a transfer ---- */

static void progress(const char *what, const char *path, uint32_t did, uint32_t total) {
  static uint32_t shown;
  sys_watchdog_feed();
  if (did != 0 && did != total && systick_millis() - shown < 150U) {
    return;
  }
  shown = systick_millis();
  canvas_clear();
  ui_header("USB", NULL);
  text_bold(4, 17, what, Black);
  text_fit(4, 29, path, 120, Black);
  ui_bar(4, 43, 120, 11, (int)(did / 1024U), (int)(total / 1024U) + (total < 1024U));
  display_flush(canvas_buffer());
}

/* ---- commands ---- */

static void cmd_help(const char *a) {
  (void)a;
  say("info                 version, battery, hen\r\n"
      "log                  recent events\r\n"
      "card                 facts about the SD card\r\n"
      "power                charger and battery registers\r\n"
      "ls [folder]          list files\r\n"
      "get <file>           read a file\r\n"
      "put <size> <crc> <file>\r\n"
      "rm <file>            delete a file or an empty folder\r\n"
      "mkdir <folder>\r\n"
      "mv <from> > <to>     rename or move\r\n"
      "time [YYYY-MM-DD HH:MM:SS]\r\n"
      "screen               the picture on the screen, as 1024 bytes\r\n"
      "press <button>       up down left right ok back\r\n"
      "hold <button>\r\n"
      "restart\r\n"
      "update               restart ready for new firmware\r\n"
      "OK\r\n");
}

static void cmd_info(const char *a) {
  (void)a;
  const BatteryInfo *b = ui_battery();
  char s[64] = "version " BOKOS_VERSION;
  str_add(s, "\r\nuptime ");
  str_add_int(s, (int)(systick_millis() / 1000U));
  str_add(s, " s\r\n");
  say(s);
  if (b->valid) {
    s[0] = '\0';
    str_add(s, "battery ");
    str_add_int(s, b->percent);
    str_add(s, "% ");
    str_add_int(s, b->millivolts);
    str_add(s, " mV ");
    str_add_int(s, b->milliamps);
    str_add(s, " mA\r\n");
    say(s);
  }
  say(storage_state() == StorageReady ? "card ready\r\n" : "card missing\r\n");
  s[0] = '\0';
  str_add(s, "hen level ");
  str_add_int(s, hen_level());
  str_add(s, ", ");
  str_add(s, hen_rank(hen_level()));
  str_add(s, ui_locked() ? "\r\nlocked\r\nOK\r\n" : "\r\nOK\r\n");
  say(s);
}

static void cmd_log(const char *a) {
  (void)a;
  char buf[128];
  int at = 0, n;
  while ((n = log_read(at, buf, sizeof buf)) > 0 && usb_write(buf, n)) {
    at += n;
  }
  say("OK\r\n");
}

static void cmd_ls(const char *a) {
  static StorageEntry e[128];
  char path[PATH_MAX];
  int n = clean_path(a, path) ? storage_list(path, e, 128) : -1;
  if (n < 0) {
    fail("no such folder");
    return;
  }
  for (int i = 0; i < n; i++) {
    char s[STORAGE_NAME_MAX + 24] = "";
    if (e[i].is_dir) {
      str_add(s, "dir");
    } else {
      str_add_int(s, e[i].size > 0x7FFFFFFFU ? 0x7FFFFFFF : (int)e[i].size);
    }
    str_add(s, "\t");
    str_add(s, e[i].name);
    str_add(s, e[i].truncated ? "...\r\n" : "\r\n");
    say(s);
  }
  say(n == 128 ? "OK first 128 only\r\n" : "OK\r\n");
}

static void cmd_card(const char *a) {
  (void)a;
  static char s[256];
  storage_describe(s);
  say(s);
  say("OK\r\n");
}

static void cmd_power(const char *a) {
  (void)a;
  static char s[256];
  battery_describe(s);
  say(s);
  say("OK\r\n");
}

static void cmd_get(const char *a) {
  char path[PATH_MAX], s[32] = "OK ";
  uint32_t size;
  if (!clean_path(a, path) || !storage_size(path, &size)) {
    fail("no such file");
    return;
  }
  if (!storage_open(path, false)) {
    fail("can't read it");
    return;
  }
  str_add_int(s, (int)size);
  str_add(s, "\r\n");
  say(s);
  uint32_t did = 0, crc = 0;
  while (did < size) {
    progress("Sending", path, did, size);
    uint32_t left = size - did;
    int n = storage_next(chunk, left < CHUNK ? (int)left : CHUNK);
    if (n <= 0 || !usb_write(chunk, n)) {
      break; /* the computer sees too few bytes, or a wrong CRC, and reports it */
    }
    crc = crc32(crc, chunk, n);
    did += (uint32_t)n;
  }
  storage_close();
  s[0] = '\0';
  str_add(s, "CRC ");
  str_add_hex(s, did == size ? crc : ~crc, 8);
  str_add(s, "\r\n");
  say(s);
}

static void cmd_put(const char *a) {
  char path[PATH_MAX], temp[PATH_MAX + sizeof PART];
  uint32_t size, want;
  if (!read_number(&a, 10, &size) || !read_number(&a, 16, &want) || !clean_path(a, path) || !path[0]) {
    fail("use: put <size> <crc> <file>");
    return;
  }
  temp[0] = '\0';
  str_add(temp, path);
  str_add(temp, PART);
  if (!storage_open(temp, true)) {
    fail("can't write there");
    return;
  }
  say("READY\r\n");
  uint32_t did = 0, crc = 0, heard = systick_millis();
  bool good = true;
  while (did < size) {
    int want_now = size - did < CHUNK ? (int)(size - did) : CHUNK, n = 0;
    progress("Receiving", path, did, size);
    while (n < want_now && systick_millis() - heard < QUIET_MS) {
      int got = usb_read(chunk + n, want_now - n);
      if (got > 0) {
        n += got;
        heard = systick_millis();
      } else {
        delay_us(50);
      }
    }
    if (n < want_now) {
      good = false;
      break;
    }
    /* Keep taking the bytes even if the card is full, or they would be read as commands. */
    good = good && storage_append(chunk, n);
    crc = crc32(crc, chunk, n);
    did += (uint32_t)n;
    say(".");
    heard = systick_millis();
  }
  good = storage_close() && good;
  uint32_t old;
  bool exists = storage_size(path, &old);
  if (!good || crc != want) {
    storage_delete(temp);
    fail(did < size ? "the transfer stopped" : good ? "arrived damaged" : "the card is full or failing");
  } else if ((exists && !storage_delete(path)) || !storage_rename(temp, path)) {
    fail("can't replace the old file");
  } else {
    say("OK\r\n");
  }
}

static void answer(bool good, const char *why) {
  if (good) {
    say("OK\r\n");
  } else {
    fail(why);
  }
}

static void cmd_rm(const char *a) {
  char path[PATH_MAX];
  answer(clean_path(a, path) && path[0] && storage_delete(path), "can't delete that");
}

static void cmd_mkdir(const char *a) {
  char path[PATH_MAX];
  answer(clean_path(a, path) && path[0] && storage_mkdir(path), "can't make that folder");
}

static void cmd_mv(const char *a) { /* ">" can't be part of a file name on the card */
  char from[PATH_MAX], to[PATH_MAX], left[PATH_MAX] = "";
  const char *cut = strchr(a, '>');
  if (!cut || cut - a >= PATH_MAX) {
    fail("use: mv <from> > <to>");
    return;
  }
  str_add_n(left, a, (int)(cut - a));
  answer(clean_path(left, from) && clean_path(cut + 1, to) && from[0] && to[0] && storage_rename(from, to),
         "can't rename that");
}

static void cmd_time(const char *a) {
  DateTime t;
  uint32_t v[6];
  if (*a) {
    for (int i = 0; i < 6; i++) {
      while (*a == '-' || *a == ':') {
        a++;
      }
      if (!read_number(&a, 10, &v[i])) {
        fail("use: time YYYY-MM-DD HH:MM:SS");
        return;
      }
    }
    t = (DateTime){(int)v[0], (int)v[1], (int)v[2], (int)v[3], (int)v[4], (int)v[5]};
    bool sane = v[0] >= 2000 && v[0] <= 2099 && v[1] >= 1 && v[1] <= 12 && v[2] >= 1 && v[2] <= 31 &&
                v[3] <= 23 && v[4] <= 59 && v[5] <= 59;
    if (!sane || !rtc_set(&t)) {
      fail("couldn't set it");
      return;
    }
  }
  if (!rtc_get(&t)) {
    fail("the clock isn't set");
    return;
  }
  char s[40] = "";
  str_add_int(s, t.year);
  str_add(s, "-");
  str_add_02(s, t.month);
  str_add(s, "-");
  str_add_02(s, t.day);
  str_add(s, " ");
  str_add_02(s, t.hour);
  str_add(s, ":");
  str_add_02(s, t.minute);
  str_add(s, ":");
  str_add_02(s, t.second);
  str_add(s, "\r\nOK\r\n");
  say(s);
}

static void cmd_screen(const char *a) {
  (void)a;
  say("OK 1024\r\n");
  usb_write(canvas_buffer(), CANVAS_BYTES);
  say("\r\n");
}

static void press(const char *name, bool hold) {
  static const char *const NAMES[ButtonCount] = {
      [ButtonUp] = "up",       [ButtonDown] = "down", [ButtonLeft] = "left",
      [ButtonRight] = "right", [ButtonOk] = "ok",     [ButtonBack] = "back"};
  for (int i = 0; i < ButtonCount; i++) {
    if (str_order(NAMES[i], name) == 0) {
      say("OK\r\n"); /* first: the press may restart the device */
      ui_press((Button)i, hold);
      return;
    }
  }
  fail("up, down, left, right, ok or back");
}

static void cmd_press(const char *a) {
  press(a, false);
}
static void cmd_hold(const char *a) {
  press(a, true);
}

static void cmd_restart(const char *a) {
  (void)a;
  say("OK\r\n");
  delay_ms(100); /* let the answer out */
  sys_restart();
}

static void cmd_update(const char *a) {
  (void)a;
  say("OK\r\n");
  delay_ms(100);
  sys_enter_update_mode();
}

static const struct {
  const char *name;
  void (*run)(const char *args);
  bool when_locked;
} COMMANDS[] = {
    {"help", cmd_help, true},    {"info", cmd_info, true},        {"log", cmd_log, false}, {"card", cmd_card, false},
    {"power", cmd_power, false},
    {"ls", cmd_ls, false},       {"get", cmd_get, false},         {"put", cmd_put, false},
    {"rm", cmd_rm, false},       {"mkdir", cmd_mkdir, false},     {"mv", cmd_mv, false},
    {"time", cmd_time, false},   {"screen", cmd_screen, false},   {"press", cmd_press, false},
    {"hold", cmd_hold, false},   {"restart", cmd_restart, false}, {"update", cmd_update, false},
};

static void run(void) {
  const char *args = line;
  while (*args && *args != ' ') {
    args++;
  }
  size_t n = (size_t)(args - line);
  while (*args == ' ') {
    args++;
  }
  for (unsigned i = 0; i < sizeof COMMANDS / sizeof COMMANDS[0]; i++) {
    if (strlen(COMMANDS[i].name) == n && memcmp(COMMANDS[i].name, line, n) == 0) {
      if (ui_locked() && !COMMANDS[i].when_locked) {
        fail("locked: unlock it on the device first");
      } else {
        COMMANDS[i].run(args);
      }
      return;
    }
  }
  fail("unknown command, try: help");
}

void shell_poll(void) {
  char c;
  if (!usb_connected()) {
    line_len = 0;
    line_too_long = false;
    return;
  }
  while (usb_read(&c, 1) == 1) {
    if (c == '\r' || c == '\n') {
      line[line_len] = '\0';
      bool any = line_len > 0, bad = line_too_long;
      line_len = 0;
      line_too_long = false;
      if (bad) {
        fail("that line is too long");
      } else if (any) {
        run();
        return; /* draw a frame before the next one */
      }
    } else if ((c == 8 || c == 127) && line_len > 0) {
      line_len--;
    } else if ((unsigned char)c >= ' ' && c != 127) {
      if (line_len < LINE_MAX) {
        line[line_len++] = c;
      } else {
        line_too_long = true;
      }
    }
  }
}
