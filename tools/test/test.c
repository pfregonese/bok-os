/* Tests for the parts that can be proven on a computer: make test */
#include "../fake_remote.h"
#include "iso14443a.h"
#include "settings.h"
#include "storage.h"
#include "str.h"
#include "subghz_decode.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;
#define CHECK(x) (checks++, (x) ? (void)0 : (failures++, (void)printf("FAILED %s:%d  %s\n", __FILE__, __LINE__, #x)))

/* ---- Sub-GHz ---- */

static RemoteCode got;
static int reports;
static int last_kind;

static void feed(bool level, uint32_t us) {
  RemoteCode c;
  if (subghz_decode_feed(level, us, &c)) {
    got = c;
    last_kind = (int)c.kind;
    reports++;
  }
}

static uint32_t jitter(uint32_t us, int percent) {
  int spread = (int)us * percent / 100;
  return us + (spread ? (uint32_t)(rand() % (2 * spread + 1) - spread) : 0);
}

static void noise(int pulses) {
  for (int i = 0; i < pulses; i++) {
    feed(i & 1, 20 + (uint32_t)(rand() % 600));
  }
}

static void transmit(int kind, uint32_t code, int times, int percent, bool glitches) {
  uint16_t us[FAKE_MAX];
  for (int t = 0; t < times; t++) {
    int n = fake_remote(kind, code, us);
    for (int i = 0; i < n; i++) {
      uint32_t d = jitter(us[i], percent);
      if (glitches && d > 400 && rand() % 12 == 0) { /* a spike in the middle of a pulse */
        uint32_t a = d / 2;
        feed(!(i & 1), a);
        feed(i & 1, 20);
        feed(!(i & 1), d - a - 20);
      } else {
        feed(!(i & 1), d);
      }
    }
  }
}

static void restart(void) {
  subghz_decode_reset();
  reports = 0;
  memset(&got, 0, sizeof got);
}

static void test_subghz(void) {
  for (int round = 0; round < 200; round++) {
    bool rough = round % 2;
    int percent = rough ? 12 : 3;
    uint32_t c24 = ((uint32_t)rand() & 0xFFFFFF) | 1, c12 = (uint32_t)rand() & 0xFFF;
    restart();
    noise(300);
    transmit(FakePt2262, c24, 5, percent, rough);
    feed(true, 300);
    CHECK(reports >= 2 && got.kind == RemotePt2262 && got.code == c24 && got.bits == 24);
    restart();
    noise(300);
    transmit(FakeCame, c12, 5, percent, rough);
    feed(true, 300);
    CHECK(reports >= 2 && got.kind == RemoteCame && got.code == c12 && got.bits == 12);
    restart();
    noise(300);
    transmit(FakeNice, c12, 5, percent, rough);
    feed(true, 300);
    CHECK(reports >= 2 && got.kind == RemoteNice && got.code == c12);
    restart();
    noise(300);
    transmit(FakeKeeloq, c24, 3, percent, rough);
    feed(true, 300);
    CHECK(reports >= 1 && got.kind == RemoteRolling && got.code == 0); /* its code is never kept */
    restart();
    transmit(FakeOdd, c24, 4, 3, false);
    feed(true, 300);
    CHECK(reports >= 2 && got.kind == RemoteUnknown && got.pulses == 41 && got.code == 0);
  }
  /* One message alone isn't enough: noise could have made it. */
  restart();
  transmit(FakePt2262, 0xABCDEF, 1, 0, false);
  feed(true, 300);
  CHECK(reports == 0);
  /* Two different codes in a row don't confirm each other. */
  transmit(FakePt2262, 0x123456, 1, 0, false);
  feed(true, 300);
  CHECK(reports == 0);
  /* An hour's worth of plain noise must not invent a remote. */
  restart();
  int known = 0;
  for (int i = 0; i < 20000000; i++) {
    uint32_t us = 10 + (uint32_t)(rand() % (rand() % 50 ? 700 : 9000));
    int before = reports;
    feed(i & 1, us);
    known += reports != before && last_kind != RemoteUnknown;
  }
  CHECK(known == 0);
  if (reports) {
    printf("note: %d unknown signals from 20 million noise pulses\n", reports);
  }
}

/* ---- NFC: pretend cards that follow the standard's state machine ---- */

typedef struct {
  uint8_t uid[10];
  int len;
  uint8_t atqa[2], sak;
  int state; /* 0 idle, 1 ready, 2 active, 3 halted */
  int level;
} Fake;
static Fake fakes[2];
static int fake_count;
static int damage; /* flip a bit in the nth answer from now */

static int level_bytes(const Fake *c, int level, uint8_t *out) {
  int levels = c->len == 4 ? 1 : c->len == 7 ? 2 : 3;
  if (level < levels - 1) {
    out[0] = 0x88;
    memcpy(out + 1, c->uid + level * 3, 3);
  } else {
    memcpy(out, c->uid + level * 3, 4);
  }
  out[4] = out[0] ^ out[1] ^ out[2] ^ out[3];
  return levels;
}

static int fake_answer(Fake *c, const uint8_t *tx, int len, uint8_t *rx) {
  uint8_t part[5];
  if (len == 4 && tx[0] == 0x50) {
    c->state = c->state == 2 ? 3 : 0;
    return 0;
  }
  if (c->state != 1 || tx[0] != 0x93 + 2 * c->level) {
    c->state = c->state == 3 ? 3 : 0;
    return 0;
  }
  int levels = level_bytes(c, c->level, part);
  if (len == 2 && tx[1] == 0x20) {
    memcpy(rx, part, 5);
    return 5;
  }
  uint16_t crc = iso14443a_crc(tx, 7);
  if (len == 9 && tx[1] == 0x70 && !memcmp(tx + 2, part, 5) && tx[7] == (crc & 0xFF) && tx[8] == crc >> 8) {
    bool last = c->level == levels - 1;
    rx[0] = last ? c->sak : 0x04;
    crc = iso14443a_crc(rx, 1);
    rx[1] = (uint8_t)crc;
    rx[2] = (uint8_t)(crc >> 8);
    c->level++;
    c->state = last ? 2 : 1;
    return 3;
  }
  return 0;
}

static int merge(uint8_t a[2][8], const int *n, uint8_t *rx) {
  int out = 0;
  for (int i = 0; i < fake_count; i++) {
    if (!n[i]) {
      continue;
    }
    if (out && (out != n[i] || memcmp(rx, a[i], (size_t)out))) {
      return NFC_RX_COLLISION;
    }
    out = n[i];
    memcpy(rx, a[i], (size_t)out);
  }
  if (out && damage && --damage == 0) {
    rx[out - 1] ^= 0x10;
  }
  return out;
}

static int fake_wake(uint8_t *rx, int max) {
  (void)max;
  uint8_t a[2][8];
  int n[2] = {0};
  for (int i = 0; i < fake_count; i++) {
    fakes[i].state = 1;
    fakes[i].level = 0;
    memcpy(a[i], fakes[i].atqa, 2);
    n[i] = 2;
  }
  return merge(a, n, rx);
}

static int fake_exchange(const uint8_t *tx, int len, bool anticollision, uint8_t *rx, int max) {
  (void)max;
  CHECK(anticollision == (len == 2));
  uint8_t a[2][8];
  int n[2] = {0};
  for (int i = 0; i < fake_count; i++) {
    n[i] = fake_answer(&fakes[i], tx, len, a[i]);
  }
  return merge(a, n, rx);
}

static void test_nfc(void) {
  static const NfcRadio RADIO = {fake_wake, fake_exchange};
  NfcCard c;
  /* Worked examples from ISO/IEC 14443-3 annex B. */
  CHECK(iso14443a_crc((const uint8_t[]){0x00, 0x00}, 2) == 0x1EA0);
  CHECK(iso14443a_crc((const uint8_t[]){0x12, 0x34}, 2) == 0xCF26);

  fake_count = 0;
  CHECK(iso14443a_read_card(&RADIO, &c) == CardNone);

  static const Fake CARDS[] = {
      {{0xDE, 0xAD, 0xBE, 0xEF}, 4, {0x04, 0x00}, 0x08, 0, 0},
      {{0x04, 0xA2, 0x3B, 0x1C, 0x5D, 0x6E, 0x80}, 7, {0x44, 0x00}, 0x00, 0, 0},
      {{0x04, 1, 2, 3, 4, 5, 6, 7, 8, 9}, 10, {0x84, 0x00}, 0x20, 0, 0}};
  for (int i = 0; i < 3; i++) {
    fakes[0] = CARDS[i];
    fake_count = 1;
    for (int again = 0; again < 3; again++) { /* still readable after being told to halt */
      memset(&c, 0xFF, sizeof c);
      CHECK(iso14443a_read_card(&RADIO, &c) == CardFound);
      CHECK(c.uid_len == CARDS[i].len && !memcmp(c.uid, CARDS[i].uid, (size_t)c.uid_len));
      CHECK(c.sak == CARDS[i].sak && !memcmp(c.atqa, CARDS[i].atqa, 2));
      CHECK(fakes[0].state == 3);
    }
    /* Any damaged answer after the first must be noticed, never shown as a wrong ID. */
    for (int at = 2; at <= 1 + 2 * (i + 1); at++) {
      damage = at;
      CHECK(iso14443a_read_card(&RADIO, &c) == CardUnstable);
      damage = 0;
    }
  }
  fakes[0] = CARDS[0];
  fakes[1] = CARDS[0];
  fakes[1].uid[2] ^= 1;
  fake_count = 2;
  CHECK(iso14443a_read_card(&RADIO, &c) == CardSeveral);

  c = (NfcCard){.uid = {0x08, 1, 2, 3}, .uid_len = 4, .sak = 0x20};
  CHECK(iso14443a_random_id(&c));
  CHECK(!strcmp(iso14443a_describe(&c), "Smart card"));
  c.uid[0] = 0x04;
  CHECK(!iso14443a_random_id(&c));
}

/* ---- settings files from older versions ---- */

static uint8_t file[64];
static int file_len;
int storage_read(const char *p, uint32_t off, void *b, int len) {
  (void)p, (void)off;
  len = len < file_len ? len : file_len;
  memcpy(b, file, (size_t)len);
  return file_len ? len : -1;
}
bool storage_write(const char *p, const void *b, int len) {
  (void)p;
  memcpy(file, b, (size_t)len);
  file_len = len;
  return true;
}
bool storage_mkdir(const char *p) { (void)p; return true; }
void display_set_contrast(uint8_t v) { (void)v; }
void notify_configure(bool h, int v) { (void)h; (void)v; }

static void test_settings(void) {
  Settings fresh = settings;
  static const uint8_t OLD[16] = {'B', 'O', 'K', '1', 4, 30, 2, 0, 1, 0, 1, 0, 7, 0, 9, 0};
  memcpy(file, OLD, 16);
  file_len = 16;
  settings_load();
  CHECK(settings.brightness == 4 && settings.contrast == 30 && settings.calm == 1);
  CHECK(settings.best_run == 7 && settings.best_snake == 9);
  CHECK(settings.meals == 0 && settings.lock == LockOff);
  settings.meals = 321;
  settings.lock = LockPin;
  settings.pin_len = 4;
  settings.pin_hash = 0x12345678;
  settings_save();
  Settings saved = settings;
  settings = fresh;
  settings_load();
  CHECK(!memcmp(&saved, &settings, sizeof saved));
  file[11] = 9; /* an impossible lock must not lock anyone out */
  settings_load();
  CHECK(settings.lock == LockOff);
  settings = fresh;
  file_len = 12; /* cut short */
  settings_load();
  CHECK(!memcmp(&fresh, &settings, sizeof fresh));
}

static void test_str(void) {
  char s[40] = "";
  str_add_hex(s, 0x0A1B2C, 6);
  CHECK(!strcmp(s, "0A1B2C"));
  CHECK(str_order("apple", "Banana") < 0 && str_order("TV", "tv") == 0 && str_order("tv 2", "TV") > 0);
  CHECK(str_equal("a", "a") && !str_equal("a", "ab") && !str_equal("ab", "a"));
}

int main(void) {
  srand(7);
  test_str();
  test_nfc();
  test_settings();
  test_subghz();
  printf("%d checks, %d failed\n", checks, failures);
  return failures != 0;
}
