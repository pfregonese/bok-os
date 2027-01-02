/*
 * Runs the real UI and app code (the Makefile's UI_C, plus kernel/input.c) in a browser, for
 * the playable Flipper on the website. The hardware is replaced by the stand-ins below; the
 * radio, infrared and NFC signals are made up.
 *
 * Time is virtual. Firmware code is free to block in delay_ms(): every frame it shows is
 * queued with the time it was shown at, and site/flipper.js plays the queue back.
 */
#include "../fake_remote.h"
#include "apps.h"
#include "buttons.h"
#include "cc1101.h"
#include "display.h"
#include "ir.h"
#include "light.h"
#include "log.h"
#include "nfc.h"
#include "../fake_card.h"
#include "notify.h"
#include "rtc.h"
#include "settings.h"
#include "storage.h"
#include "sys.h"
#include "systick.h"
#include <string.h>

#define EXPORT(name) __attribute__((export_name(#name)))
#define IMPORT(name) __attribute__((import_module("env"), import_name(#name)))

IMPORT(tune) extern void js_tune(const Note *notes, int volume);
IMPORT(buzz) extern void js_buzz(uint32_t ms);

#define QUEUE 256
static struct {
  uint32_t ms;
  uint8_t fb[CANVAS_BYTES];
} queue[QUEUE];
static int queued;

static uint64_t now_us;
static bool down[ButtonCount];
static int percent = 82, milliamps = -96, wall_hour = 14, wall_minute, wall_second;
static int year = 2027, month = 1, day = 1;
static int state; /* 0 running, 1 off, 2 restart, 3 update mode */
static int backlight = 178; /* the default brightness */

/* ---- what the page calls ---- */

EXPORT(press) void web_press(int b, int is_down) { down[b] = is_down != 0; }
EXPORT(clock) void web_clock(int y, int mo, int d, int h, int mi, int s) {
  year = y; month = mo; day = d; wall_hour = h; wall_minute = mi;
  wall_second = s - (int)(now_us / 1000000U); /* time since startup is added back on */
}
EXPORT(battery) void web_battery(int pct, int ma) { percent = pct; milliamps = ma; }
EXPORT(frames) int web_frames(void) { return queued; }
EXPORT(frame_ms) uint32_t web_frame_ms(int i) { return queue[i].ms; }
EXPORT(frame_fb) const uint8_t *web_frame_fb(int i) { return queue[i].fb; }
EXPORT(state) int web_state(void) { return state; }
EXPORT(backlight) int web_backlight(void) { return backlight; }
EXPORT(now) uint32_t web_now(void) { return systick_millis(); }
/* seed: anything. splash: 0 starts on the home screen. calm: 1 = less animation. */
EXPORT(start) void web_start(uint32_t seed, int splash, int calm) {
  now_us = seed % 1000000U;
  settings_load();
  settings.calm = (uint8_t)calm;
  settings.timeout = SETTINGS_TIMEOUT_COUNT - 1; /* the page decides when to pause, not us */
  settings_apply();
  queued = 0;
  if (splash) {
    boot_animation();
  }
  nav_push(&HOME_SCREEN);
}
/* Forgets the frames already played and runs the GUI loop once. */
EXPORT(step) void web_step(void) {
  queued = 0;
  if (state == 0) {
    nav_frame();
  }
}

/* ---- time: input is scanned every 5ms of it, as the real service task does ---- */

static void advance(uint64_t us) {
  static uint64_t next_scan;
  uint64_t end = now_us + us;
  while (next_scan <= end) {
    now_us = next_scan > now_us ? next_scan : now_us;
    next_scan = now_us + 5000U;
    input_scan();
  }
  now_us = end;
}
uint32_t systick_millis(void) { return (uint32_t)(now_us / 1000U); }
uint32_t micros(void) { return (uint32_t)now_us; }
void delay_ms(uint32_t ms) { advance((uint64_t)ms * 1000U); }
void delay_us(uint32_t us) { advance(us); }
bool button_pressed(Button b) { return down[b]; }

/* ---- screen, lights, sound ---- */

void display_flush(const uint8_t *fb) {
  if (queued < QUEUE && state == 0) {
    queue[queued].ms = systick_millis();
    memcpy(queue[queued].fb, fb, CANVAS_BYTES);
    queued++;
  }
  advance(4000);
}
void display_set_contrast(uint8_t v) { (void)v; }
void light_backlight(uint8_t v) { backlight = v; }
void light_rgb(uint8_t r, uint8_t g, uint8_t b) { (void)r; (void)g; (void)b; }

const Note TUNE_BOOT[] = {{523, 70}, {659, 70}, {784, 70}, {1047, 140}, {0, 0}};
const Note TUNE_OK[] = {{1319, 25}, {0, 0}};
const Note TUNE_BACK[] = {{880, 25}, {0, 0}};
const Note TUNE_SCORE[] = {{988, 40}, {1319, 80}, {0, 0}};
const Note TUNE_LOSE[] = {{440, 120}, {349, 120}, {262, 240}, {0, 0}};
const Note TUNE_FOUND[] = {{784, 60}, {0, 30}, {1175, 110}, {0, 0}};
static bool haptics_on;
static int volume;
void notify_configure(bool haptics, int v) { haptics_on = haptics; volume = v; }
void notify_haptic(uint32_t ms) { if (haptics_on) js_buzz(ms); }
void notify_tune(const Note *t) { if (volume) js_tune(t, volume); }
void notify_silence(void) {}

/* ---- system ---- */

void log_line(const char *text) { (void)text; }
void sys_watchdog_feed(void) {}
bool sys_recovered_from_crash(void) { return false; }
void sys_enter_update_mode(void) { state = 3; __builtin_trap(); } /* the page catches these */
void sys_restart(void) { state = 2; __builtin_trap(); }
void battery_read(BatteryInfo *b) { *b = (BatteryInfo){true, percent, 3700 + percent * 5, milliamps, 27, 98}; }
UsbPower battery_usb_power(void) { return UsbAbsent; }
void battery_disconnect(void) { state = 1; }

static int clock_offset; /* seconds, from Set time */
static int seconds_today(void) {
  int s = wall_hour * 3600 + wall_minute * 60 + wall_second + (int)(now_us / 1000000U) + clock_offset;
  return ((s % 86400) + 86400) % 86400;
}
bool rtc_get(DateTime *t) {
  int s = seconds_today();
  *t = (DateTime){year, month, day, s / 3600, s / 60 % 60, s % 60};
  return true;
}
bool rtc_set(const DateTime *t) {
  clock_offset += t->hour * 3600 + t->minute * 60 + t->second - seconds_today();
  year = t->year; month = t->month; day = t->day;
  return true;
}

/* ---- pretend radio signals ---- */

static uint32_t tuned;
void cc1101_init(void) {}
void cc1101_reset(void) {}
void cc1101_sleep(void) {}
void cc1101_tune(uint32_t khz) { tuned = khz; }
int cc1101_read_rssi_dbm(void) { /* someone nearby keeps pressing a 433.92MHz remote */
  int off = tuned > 433920U ? (int)(tuned - 433920U) : (int)(433920U - tuned);
  uint32_t t = systick_millis() % 2600U;
  int lift = t < 1100U && t / 90U % 3U ? 48 - off / 5 : 0;
  return -101 + (int)random_below(6) + (lift > 0 ? lift : 0);
}

/* The same neighbour's remote, when listening for remotes. */
static bool listening;
static uint64_t air_us;
void cc1101_listen(uint32_t khz) { tuned = khz; listening = true; air_us = now_us; }
void cc1101_listen_stop(void) { listening = false; }
bool cc1101_next_pulse(bool *level, uint32_t *us) {
  static uint16_t p[FAKE_MAX];
  static int n, i;
  static bool on;
  if (!listening || air_us >= now_us) return false;
  uint32_t t = (uint32_t)(air_us / 1000U) % 5200U;
  if (tuned == 433920U && t > 2600U && t < 3700U) {
    if (i >= n) { n = fake_remote(FakePt2262, 0x5A3C71, p); i = 0; }
    *level = !(i & 1);
    *us = p[i++];
    on = *level;
  } else {
    i = n;
    on = !on;
    *level = on;
    *us = 30 + random_below(500);
  }
  air_us += *us;
  return true;
}

static uint32_t nfc_since, ir_since;
static bool ir_listening;
void nfc_init(void) {}
void nfc_reset(void) {}
bool nfc_field_on_iso14443a(void) { nfc_since = systick_millis(); return true; }
const NfcRadio NFC_RADIO = FAKE_CARD_RADIO;
CardResult nfc_read_card(NfcCard *c) { /* a sticker arrives after 2s, and keeps what is written to it */
  static bool made;
  if (!made) {
    made = true;
    fake_reset((const uint8_t[]){0x04, 0xB0, 0x4B, 0x0C, 0x1A, 0x2B, 0x80}, 7, 0x00, 0x0F);
    nfc_compose(&fake_card.d, "https://bok-os.com", true);
  }
  if (systick_millis() - nfc_since < 2000U) return CardNone;
  CardResult r = iso14443a_read_card(&NFC_RADIO, c);
  return r == CardNone ? iso14443a_read_card(&NFC_RADIO, c) : r;
}
void ir_capture_start(void) { ir_listening = true; ir_since = systick_millis(); }
void ir_capture_stop(void) { ir_listening = false; }
bool ir_capture_take(IrSignal *s) { /* a remote is pressed after 2.5s */
  if (!ir_listening || systick_millis() - ir_since < 2500U) {
    return false;
  }
  uint8_t cmd = (uint8_t)random_below(256);
  uint32_t v = 0xFB04U | (uint32_t)cmd << 16 | (uint32_t)(uint8_t)~cmd << 24;
  int n = 0;
  s->us[n++] = 9012; s->us[n++] = 4480;
  for (int i = 0; i < 32; i++) { s->us[n++] = 570; s->us[n++] = v >> i & 1U ? 1680 : 555; }
  s->us[n++] = 572;
  s->count = (uint16_t)n;
  return true;
}
void ir_send(const IrSignal *s) {
  for (int i = 0; i < s->count; i++) advance(s->us[i]);
}

/* ---- a small SD card in memory; gone when the page is closed ---- */

#define FILES 32
static struct { bool used, dir; char path[64]; int len; uint8_t data[4600]; } disk[FILES];
static bool same(const char *a, const char *b) {
  while (*a && *a == *b) { a++; b++; }
  return *a == *b;
}
static int find(const char *p) {
  for (int i = 0; i < FILES; i++) if (disk[i].used && same(disk[i].path, p)) return i;
  return -1;
}
static int add(const char *p, bool dir) {
  if (strlen(p) >= sizeof disk[0].path) return -1;
  for (int i = 0; i < FILES; i++) {
    if (!disk[i].used) {
      disk[i].used = true; disk[i].dir = dir; disk[i].len = 0;
      memcpy(disk[i].path, p, strlen(p) + 1);
      return i;
    }
  }
  return -1;
}
static void seed_disk(void) {
  static bool done;
  if (done) return;
  done = true;
  add("BOKOS", true);
  add("music", true);
  static const struct { const char *name, *text; } TEXT[] = {
      {"README.TXT", "Welcome to Bok OS!\n\nThis is a pretend SD card. It forgets everything when you close the page.\n\nThe rest is the real thing: the same code that draws on the Flipper is drawing this."},
      {"hen facts.txt", "1. She likes corn. Press Down on the home screen.\n\n2. She goes to bed early.\n\n3. Press Up to hear what she thinks.\n\n4. She hatched on January 1, 2027."}};
  for (unsigned i = 0; i < 2; i++) storage_write(TEXT[i].name, TEXT[i].text, (int)strlen(TEXT[i].text));
}
StorageState storage_state(void) { seed_disk(); return StorageReady; }
int storage_list(const char *path, StorageEntry *out, int max) {
  seed_disk();
  int n = 0;
  size_t len = strlen(path);
  if (len && find(path) < 0) return -1;
  for (int i = 0; i < FILES && n < max; i++) {
    const char *p = disk[i].path;
    if (!disk[i].used) continue;
    if (len) {
      if (strlen(p) <= len || memcmp(p, path, len) != 0 || p[len] != '/') continue;
      p += len + 1;
    }
    if (strchr(p, '/')) continue;
    memset(&out[n], 0, sizeof out[n]);
    memcpy(out[n].name, p, strlen(p) + 1);
    out[n].is_dir = disk[i].dir;
    out[n].size = (uint32_t)disk[i].len;
    n++;
  }
  return n;
}
int storage_read(const char *p, uint32_t off, void *b, int len) {
  seed_disk();
  int i = find(p);
  if (i < 0 || disk[i].dir) return -1;
  int n = disk[i].len - (int)off;
  n = n < 0 ? 0 : n > len ? len : n;
  memcpy(b, disk[i].data + off, (size_t)n);
  return n;
}
bool storage_write(const char *p, const void *b, int len) {
  int i = find(p);
  if (len > (int)sizeof disk[0].data || (i < 0 && (i = add(p, false)) < 0)) return false;
  memcpy(disk[i].data, b, (size_t)len);
  disk[i].len = len;
  return true;
}
bool storage_delete(const char *p) {
  int i = find(p);
  if (i >= 0) disk[i].used = false;
  return i >= 0;
}
bool storage_mkdir(const char *p) { return find(p) >= 0 || add(p, true) >= 0; }

bool storage_rename(const char *from, const char *to) {
  int i = find(from);
  size_t len = strlen(from), more = strlen(to);
  if (i < 0 || (find(to) >= 0 && find(to) != i) || more >= sizeof disk[0].path) return false;
  for (int k = 0; k < FILES; k++) { /* a folder takes its contents along */
    char *p = disk[k].path;
    size_t n = strlen(p);
    if (!disk[k].used || n <= len || memcmp(p, from, len) != 0 || p[len] != '/') continue;
    if (more + n - len >= sizeof disk[0].path) return false;
    char t[sizeof disk[0].path];
    memcpy(t, to, more);
    memcpy(t + more, p + len, n - len + 1);
    memcpy(p, t, sizeof t);
  }
  memcpy(disk[i].path, to, more + 1);
  return true;
}

bool storage_size(const char *p, uint32_t *size) {
  int i = find(p);
  if (i < 0 || disk[i].dir) return false;
  *size = (uint32_t)disk[i].len;
  return true;
}
static int open_file, open_at;
bool storage_open(const char *p, bool writing) {
  seed_disk();
  if (writing && !storage_write(p, "", 0)) return false;
  open_file = find(p);
  open_at = 0;
  return open_file >= 0 && !disk[open_file].dir;
}
int storage_next(void *b, int len) {
  int n = disk[open_file].len - open_at;
  n = n > len ? len : n;
  memcpy(b, disk[open_file].data + open_at, (size_t)n);
  open_at += n;
  return n;
}
bool storage_append(const void *b, int len) {
  if (disk[open_file].len + len > (int)sizeof disk[0].data) return false;
  memcpy(disk[open_file].data + disk[open_file].len, b, (size_t)len);
  disk[open_file].len += len;
  return true;
}
bool storage_close(void) { return true; }
