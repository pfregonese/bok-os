/*
 * Runs the real UI and app code (everything in the Makefile's UI_C) on a computer, with the
 * hardware replaced by the stand-ins below, and writes frames out as PNG-able PGM files.
 *
 *   sim <out-dir> < script
 *
 * Script, one command per line:
 *   press <up|down|left|right|ok|back>    tap            hold <button> <ms>   press and hold
 *   wait <ms>                             run frames     shot <name>          save a frame
 *   boot x <frame>                        boot animation up to that frame
 *   set <card|tag|ir|rtc|gauge|usb|percent|ma|hour|remote|code|meals|lock> <n>
 *                                         change the pretend hardware and a few settings
 *   lock                                  show the lock screen      ls    list the pretend card
 *   serve <seconds>                       offer the USB commands on a pretend serial port, and
 *                                         print its path (see tools/bok.py --port)
 *   mash <count> <seed>                   random input, for crash hunting
 */
#define _GNU_SOURCE /* pretend serial ports, on Linux */
#include "../fake_remote.h"
#include "log.h"
#include "shell.h"
#include "usb.h"
#include <fcntl.h>
#include <strings.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include "apps.h"
#include "cc1101.h"
#include "display.h"
#include "ir.h"
#include "light.h"
#include "nfc.h"
#include "../fake_card.h"
#include "notify.h"
#include "rtc.h"
#include "settings.h"
#include "storage.h"
#include "sys.h"
#include "systick.h"
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t now_us;
static uint8_t panel[1024];
static int percent = 82, milliamps = -96, hour = 14;
static int has_card = 1, has_tag, has_ir, has_rtc = 1, has_gauge = 1;
static int backlight_level, flushes;
static jmp_buf restarted; /* random input can choose "restart": carry on from the home screen */
static bool mashing;

/* time */
uint32_t systick_millis(void) { return now_us / 1000; }
uint32_t micros(void) { return now_us; }
void delay_ms(uint32_t ms) { now_us += ms * 1000; }
void delay_us(uint32_t us) { now_us += us; }

/* screen, lights, sound */
static int boot_limit; /* stop the boot animation after this many frames */
void display_flush(const uint8_t *fb) {
  memcpy(panel, fb, 1024); now_us += 3000; flushes++;
  if (boot_limit && --boot_limit == 0) longjmp(restarted, 1);
}
void display_set_contrast(uint8_t v) { (void)v; }
void light_backlight(uint8_t v) { backlight_level = v; }
void light_rgb(uint8_t r, uint8_t g, uint8_t b) { (void)r; (void)g; (void)b; }
const Note TUNE_BOOT[1], TUNE_OK[1], TUNE_BACK[1], TUNE_SCORE[1], TUNE_LOSE[1], TUNE_FOUND[1];
void notify_haptic(uint32_t ms) { (void)ms; }
void notify_tune(const Note *t) { (void)t; }
void notify_silence(void) {}
void notify_configure(bool h, int v) { (void)h; (void)v; }

/* system */
void sys_watchdog_feed(void) {}
bool sys_recovered_from_crash(void) { return false; }
void sys_enter_update_mode(void) { if (mashing) longjmp(restarted, 1); puts("-> update mode"); exit(0); }
void sys_restart(void) { if (mashing) longjmp(restarted, 1); puts("-> restart"); exit(0); }
void battery_read(BatteryInfo *b) { *b = (BatteryInfo){has_gauge, percent, 4012, milliamps, 27, 98}; }
static int has_usb;
UsbPower battery_usb_power(void) { return has_usb ? UsbPresent : UsbAbsent; }
void battery_disconnect(void) { if (mashing) longjmp(restarted, 1); puts("-> off"); exit(0); }
bool rtc_get(DateTime *t) {
  uint32_t s = now_us / 1000000 + 32;
  *t = (DateTime){2027, 1, 1, hour, 42 + (int)(s / 60 % 10), (int)(s % 60)};
  return has_rtc;
}
bool rtc_set(const DateTime *t) { (void)t; return true; }

/* radios: a noise floor with one signal on 433.92 */
static uint32_t tuned;
void cc1101_init(void) {}
void cc1101_reset(void) {}
void cc1101_sleep(void) {}
void cc1101_tune(uint32_t khz) { tuned = khz; }
static int remote = -1; /* which fake remote is being held down */
static uint32_t remote_code = 0x5A3C71;
static bool listening;
static uint64_t air_us; /* how far the made-up signal has been handed out */
void cc1101_listen(uint32_t khz) { tuned = khz; listening = true; air_us = now_us; }
void cc1101_listen_stop(void) { listening = false; }
bool cc1101_next_pulse(bool *level, uint32_t *us) {
  static uint16_t p[FAKE_MAX]; static int n, i; static bool on;
  if (!listening || air_us >= now_us) return false;
  if (remote >= 0 && (tuned / 1000 == 433 || mashing)) {
    if (i >= n) { n = fake_remote(remote, remote_code, p); i = 0; }
    *level = !(i & 1); *us = p[i++]; on = *level;
  } else { i = n; on = !on; *level = on; *us = 20 + (uint32_t)(rand() % 500); }
  air_us += *us;
  return true;
}
int cc1101_read_rssi_dbm(void) {
  int d = abs((int)tuned - 433920);
  int burst = now_us / 300000 % 4 == 0 ? 45 - d / 6 : 0;
  return -101 + rand() % 6 + (burst > 0 ? burst : 0);
}
void nfc_init(void) {}
void nfc_reset(void) {}
bool nfc_field_on_iso14443a(void) { return true; }
const NfcRadio NFC_RADIO = FAKE_CARD_RADIO;
static void put_tag(int kind) { /* set tag 0 none, 1 NTAG213, 2 Classic 1K, 3 phone, 4 two at once, 5 too far, 6 bank card */
  static const uint8_t ID[] = {0x04, 0xA2, 0x3B, 0x1C, 0x5D, 0x6E, 0x80, 1, 2, 3}, PLAIN[] = {0xDE, 0xAD, 0xBE, 0xEF}, PHONE[] = {0x08, 0x51, 0x9C, 0x22};
  has_tag = kind;
  if (kind == 1) fake_reset(ID, 7, 0x00, 0x0F);
  else if (kind == 2) fake_reset(PLAIN, 4, 0x08, 0);
  else if (kind == 3) fake_reset(PHONE, 4, 0x20, 0);
  else if (kind == 6) fake_reset(ID, 10, 0x20, 0);
  else fake_card.here = false;
}
CardResult nfc_read_card(NfcCard *c) {
  if (has_tag == 4) return CardSeveral;
  if (has_tag == 5) return CardUnstable;
  CardResult r = iso14443a_read_card(&NFC_RADIO, c);
  return r == CardNone ? iso14443a_read_card(&NFC_RADIO, c) : r;
}
void ir_capture_start(void) {}
void ir_capture_stop(void) {}
bool ir_capture_take(IrSignal *s) {
  if (!has_ir) return false;
  has_ir = 0;
  uint32_t v = 0xF708FB04U; /* NEC address 04, command 08 */
  int n = 0;
  s->us[n++] = 9012; s->us[n++] = 4480;
  for (int i = 0; i < 32; i++) { s->us[n++] = 570; s->us[n++] = v >> i & 1 ? 1680 : 555; }
  s->us[n++] = 572;
  s->count = (uint16_t)n;
  return true;
}
void ir_send(const IrSignal *s) { for (int i = 0; i < s->count; i++) now_us += s->us[i]; }

/* a small pretend SD card held in memory */
#define DISK_MAX 120
static struct { char path[300]; int dir; char *data; int len; } disk[DISK_MAX];
static int disk_n;
static bool add(const char *p, int dir, const char *d, int len) {
  if (disk_n == DISK_MAX) return false;
  strcpy(disk[disk_n].path, p); disk[disk_n].dir = dir;
  disk[disk_n].data = malloc((size_t)len + 1);
  if (d) memcpy(disk[disk_n].data, d, (size_t)len);
  disk[disk_n++].len = len;
  return true;
}
static int find(const char *p) { /* like FAT, ignoring case */
  for (int i = 0; i < disk_n; i++) if (!strcasecmp(disk[i].path, p)) return i;
  return -1;
}
static bool parent_ok(const char *p) {
  char d[300]; strcpy(d, p); char *c = strrchr(d, '/'); if (!c) return true;
  *c = 0; int i = find(d); return i >= 0 && disk[i].dir;
}
StorageState storage_state(void) { return has_card ? StorageReady : StorageNoCard; }
int storage_list(const char *path, StorageEntry *out, int max) {
  if (!has_card || (*path && find(path) < 0)) return -1;
  int n = 0; size_t L = strlen(path);
  for (int i = 0; i < disk_n && n < max; i++) {
    const char *p = disk[i].path;
    if (L) { if (strncmp(p, path, L) || p[L] != '/') continue; p += L + 1; }
    if (strchr(p, '/')) continue;
    memset(&out[n], 0, sizeof out[n]);
    strncpy(out[n].name, p, STORAGE_NAME_MAX);
    out[n].is_dir = disk[i].dir; out[n].size = (uint32_t)disk[i].len; n++;
  }
  return n;
}
int storage_read(const char *p, uint32_t off, void *b, int len) {
  int i = has_card ? find(p) : -1;
  if (i < 0 || disk[i].dir) return -1;
  int n = disk[i].len - (int)off; n = n < 0 ? 0 : n > len ? len : n;
  memcpy(b, disk[i].data + off, (size_t)n); return n;
}
bool storage_write(const char *p, const void *b, int len) {
  if (!has_card || !parent_ok(p)) return false;
  int i = find(p); if (i < 0) return add(p, 0, b, len);
  if (disk[i].dir) return false;
  disk[i].data = realloc(disk[i].data, (size_t)len + 1);
  memcpy(disk[i].data, b, (size_t)len); disk[i].len = len; return true;
}
bool storage_delete(const char *p) {
  int i = find(p); if (!has_card || i < 0) return false;
  size_t L = strlen(p);
  for (int k = 0; k < disk_n; k++) if (!strncasecmp(disk[k].path, p, L) && disk[k].path[L] == '/') return false;
  free(disk[i].data); disk[i] = disk[--disk_n]; return true;
}
bool storage_mkdir(const char *p) { if (!has_card || !parent_ok(p)) return false; int i = find(p); return i < 0 ? add(p, 1, 0, 0) : disk[i].dir; }
bool storage_rename(const char *from, const char *to) {
  int i = find(from), j = find(to); if (!has_card || i < 0 || (j >= 0 && j != i) || !parent_ok(to)) return false;
  size_t L = strlen(from);
  for (int k = 0; k < disk_n; k++) if (k != i && !strncasecmp(disk[k].path, from, L) && disk[k].path[L] == '/') {
    char t[300]; snprintf(t, sizeof t, "%s%s", to, disk[k].path + L); strcpy(disk[k].path, t);
  }
  strcpy(disk[i].path, to); return true;
}
void battery_describe(char *out) { strcpy(out, "pretend battery\r\n"); }
void storage_describe(char *out) { strcpy(out, "pretend card\r\n"); }
bool storage_size(const char *p, uint32_t *size) {
  int i = has_card ? find(p) : -1; if (i < 0 || disk[i].dir) return false;
  *size = (uint32_t)disk[i].len; return true;
}
static int open_file = -1, open_at;
bool storage_open(const char *p, bool writing) {
  if (writing && !storage_write(p, "", 0)) return false;
  int i = has_card ? find(p) : -1; if (i < 0 || disk[i].dir) return false;
  open_file = i; open_at = 0; return true;
}
int storage_next(void *b, int len) {
  int n = disk[open_file].len - open_at; n = n > len ? len : n;
  memcpy(b, disk[open_file].data + open_at, (size_t)n); open_at += n; return n;
}
bool storage_append(const void *b, int len) {
  if (!has_card) return false;
  disk[open_file].data = realloc(disk[open_file].data, (size_t)(disk[open_file].len + len + 1));
  memcpy(disk[open_file].data + disk[open_file].len, b, (size_t)len); disk[open_file].len += len; return true;
}
bool storage_close(void) { open_file = -1; return has_card; }

/* USB serial: a pseudo-terminal, so tools/bok.py can talk to the simulator */
static int pty = -1;
bool usb_connected(void) { return pty >= 0; }
int usb_read(void *b, int max) { ssize_t n = pty < 0 ? 0 : read(pty, b, (size_t)max); return n > 0 ? (int)n : 0; }
bool usb_write(const void *b, int len) {
  const char *p = b;
  while (len > 0) { ssize_t n = write(pty, p, (size_t)len); if (n > 0) { p += n; len -= (int)n; } else usleep(200); }
  return true;
}
static char logged[4000]; static int log_len;
void log_line(const char *t) {
  int n = (int)strlen(t); if (log_len + n + 2 > (int)sizeof logged) log_len = 0;
  memcpy(logged + log_len, t, (size_t)n); memcpy(logged + log_len + n, "\r\n", 2); log_len += n + 2;
}
int log_read(int off, char *out, int max) { int n = log_len - off; n = n > max ? max : n; if (n > 0) memcpy(out, logged + off, (size_t)n); return n > 0 ? n : 0; }
static void serve(int seconds) { /* runs in real time, answering commands */
  pty = posix_openpt(O_RDWR | O_NOCTTY);
  grantpt(pty); unlockpt(pty); fcntl(pty, F_SETFL, O_NONBLOCK);
  int keep = open(ptsname(pty), O_RDWR | O_NOCTTY); /* so it stays up between visitors */
  struct termios t; tcgetattr(keep, &t); cfmakeraw(&t); tcsetattr(keep, TCSANOW, &t);
  printf("%s\n", ptsname(pty)); fflush(stdout);
  for (time_t end = time(0) + seconds; time(0) < end;) { nav_frame(); shell_poll(); usleep(1000); }
}

/* input */
static InputEvent q[64]; static int qh, qt; static bool held[ButtonCount];
bool input_get(InputEvent *e) { if (qh == qt) return false; *e = q[qt++ % 64]; return true; }
bool input_held(Button b) { return held[b]; }
static void push(int b, InputType t) { q[qh++ % 64] = (InputEvent){(Button)b, t}; }
static int button(const char *s) {
  static const char *N[] = {"up", "down", "left", "right", "ok", "back"};
  for (int i = 0; i < 6; i++) if (!strcmp(s, N[i])) return i;
  fprintf(stderr, "unknown button %s\n", s); exit(2);
}
static void run(int ms) { uint32_t end = systick_millis() + (uint32_t)ms; while (systick_millis() < end) nav_frame(); }

static void shot(const char *dir, const char *name) {
  char p[512]; snprintf(p, sizeof p, "%s/%s.pgm", dir, name);
  FILE *f = fopen(p, "wb"); fprintf(f, "P5 128 64 255\n");
  for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++)
    fputc(panel[y / 8 * 128 + x] >> (y % 8) & 1 ? 0 : 255, f);
  fclose(f);
}

int main(int argc, char **argv) {
  const char *dir = argc > 1 ? argv[1] : ".";
  add("music", 1, 0, 0); add("BOKOS", 1, 0, 0); add("BOKOS/IR", 1, 0, 0);
  const char *txt = "Welcome to Bok OS.\n\nThis is a longer paragraph that has to wrap across several lines on a small screen without cutting words in half.\n\nJust (testing) some: punctuation, \"quotes\" & symbols! gjpqy\n";
  add("readme.txt", 0, txt, (int)strlen(txt));
  add("firmware.bin", 0, "\x00\x01\x02\xff\x10MZ\x90\x00 data", 14);
  add("a very long file name that will not fit.txt", 0, "x", 1);
  add("Zebra notes.txt", 0, "z", 1);
  settings_load(); settings_apply();
  nav_push(&HOME_SCREEN);
  char line[200], a[64], b[64];
  while (fgets(line, sizeof line, stdin)) {
    int n = sscanf(line, "%63s %63s", a, b), v = 0;
    char *sp = strrchr(line, ' '); if (sp) v = atoi(sp + 1);
    if (n < 1 || a[0] == '#') continue;
    if (!strcmp(a, "press")) { int k = button(b); push(k, InputPress); nav_frame(); push(k, InputShort); nav_frame(); }
    else if (!strcmp(a, "hold")) { int k = button(b); held[k] = true; push(k, InputPress); int t = 0;
      for (; t < v; t += 110) { run(110); push(k, t < 440 && t + 110 >= 440 ? InputLong : t >= 440 ? InputRepeat : InputPress); if (t + 110 < 440) qh--; }
      held[k] = false; if (v < 450) push(k, InputShort); nav_frame(); }
    else if (!strcmp(a, "wait")) run(v);
    else if (!strcmp(a, "shot")) shot(dir, b);
    else if (!strcmp(a, "boot")) { boot_limit = v; if (!setjmp(restarted)) boot_animation(); boot_limit = 0; }
    else if (!strcmp(a, "set")) {
      if (!strcmp(b, "card")) has_card = v; else if (!strcmp(b, "tag")) put_tag(v);
      else if (!strcmp(b, "ir")) has_ir = v; else if (!strcmp(b, "rtc")) has_rtc = v;
      else if (!strcmp(b, "gauge")) has_gauge = v; else if (!strcmp(b, "usb")) has_usb = v;
      else if (!strcmp(b, "percent")) percent = v; else if (!strcmp(b, "ma")) milliamps = v;
      else if (!strcmp(b, "hour")) hour = v;
      else if (!strcmp(b, "remote")) remote = v; else if (!strcmp(b, "code")) remote_code = (uint32_t)v;
      else if (!strcmp(b, "meals")) settings.meals = (uint16_t)v; else if (!strcmp(b, "lock")) settings.lock = (uint8_t)v;
      else { fprintf(stderr, "can't set %s\n", b); return 2; }
    } else if (!strcmp(a, "serve")) serve(atoi(b));
    else if (!strcmp(a, "lock")) ui_lock();
    else if (!strcmp(a, "ls")) { for (int i = 0; i < disk_n; i++) printf("%s%s\n", disk[i].path, disk[i].dir ? "/" : ""); }
    else if (!strcmp(a, "mash")) {
      static int i, locks;
      srand((unsigned)v);
      mashing = true;
      if (setjmp(restarted)) nav_home();
      for (; i < atoi(b); i++) { /* static: survives the longjmp */
        int k = rand() % 6; if (k == 5 && rand() % 2) k = 4;
        int t = rand() % 10;
        push(k, InputPress); if (t == 0) { push(k, InputLong); push(k, InputRepeat); }
        held[k] = rand() % 2; nav_frame(); if (t) push(k, InputShort); nav_frame();
        if (rand() % 50 == 0) has_card = !has_card;
        if (rand() % 20 == 0) has_ir = 1;
        if (rand() % 30 == 0) put_tag(rand() % 7);
        if (rand() % 60 == 0) { remote = rand() % (FAKE_KINDS + 1) - 1; remote_code = (uint32_t)rand(); }
        if (rand() % 90 == 0) settings.meals = (uint16_t)(rand() % 240);
        if (ui_locked()) { locks++; if (rand() % 60 == 0) { settings.lock = LockOff; ui_unlock(); } }
        if (rand() % 40 == 0) run(700);
      }
      printf("mash ok, %d frames, %d of them locked\n", flushes, locks);
    } else { fprintf(stderr, "unknown command %s\n", a); return 2; }
  }
  printf("backlight %d\n", backlight_level);
  return 0;
}
