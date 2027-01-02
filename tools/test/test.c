/* Tests for the parts that can be proven on a computer: make test */
#include "../fake_remote.h"
#include "iso14443a.h"
#include "../fake_card.h"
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
  static const NfcRadio RADIO = {fake_wake, fake_exchange, NULL};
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

/* ---- reading and writing whole cards ---- */

static char disk[20000];
static int disk_len, disk_at;
bool storage_open(const char *p, bool writing) {
  (void)p;
  disk_at = 0;
  disk_len = writing ? 0 : disk_len;
  return true;
}
int storage_next(void *b, int len) {
  int n = disk_len - disk_at < len ? disk_len - disk_at : len;
  memcpy(b, disk + disk_at, (size_t)n);
  disk_at += n;
  return n;
}
bool storage_append(const void *b, int len) {
  memcpy(disk + disk_len, b, (size_t)len);
  disk_len += len;
  return true;
}
bool storage_close(void) { return true; }

static const NfcRadio CARD_RADIO = FAKE_CARD_RADIO;
static NfcKeys all_keys;
static NfcDump seen, again;

/* Runs a job to its end, putting the card back whenever it goes missing. */
static JobState finish(NfcJob *job, JobState (*step)(NfcJob *, const NfcRadio *, const NfcKeys *), int leave_every) {
  for (int i = 0; i < 3000; i++) {
    JobState s = step(job, &CARD_RADIO, &all_keys);
    if (s == JobLost) {
      fake_card.here = true;
      fake_card.leave_after = leave_every;
    } else if (s != JobWorking) {
      return s;
    }
  }
  return JobLost;
}

static JobState read_it(int leave_every) {
  NfcJob job;
  memset(&seen, 0, sizeof seen);
  seen.card = fake_card.d.card;
  fake_card.here = true;
  fake_card.leave_after = leave_every;
  nfc_read_begin(&job, &seen);
  JobState s = finish(&job, nfc_read_step, leave_every);
  fake_card.leave_after = 0;
  return s;
}

static int write_it(NfcDump *from, int leave_every, JobState want) {
  NfcJob job;
  fake_card.here = true;
  fake_card.leave_after = leave_every;
  nfc_write_begin(&job, from, &fake_card.d.card);
  CHECK(finish(&job, nfc_write_step, leave_every) == want);
  fake_card.leave_after = 0;
  return job.missed;
}

static bool same_contents(const NfcDump *a, const NfcDump *b) {
  return a->kind == b->kind && a->units == b->units && !memcmp(a->data, b->data, (size_t)(a->units * dump_unit_size(a)));
}

static void test_crypto1(void) {
  /* A published recording of a card and a reader opening a sector with FFFFFFFFFFFF. */
  const uint8_t key[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  uint32_t uid = __builtin_bswap32(0x9c599b32), nonce = __builtin_bswap32(0x82a4166c);
  uint32_t reader = __builtin_bswap32(0xa1e458ce);
  Crypto1 c;
  crypto1_init(&c, key);
  crypto1_word(&c, uid ^ nonce);
  for (int i = 0; i < 32; i++) {
    crypto1_bit(&c, (reader >> i & 1) ^ crypto1_peek(&c));
  }
  CHECK((__builtin_bswap32(0x6eea41e0) ^ crypto1_word(&c, 0)) == crypto1_nonce_after(nonce, 64));
  CHECK((__builtin_bswap32(0x5cadf439) ^ crypto1_word(&c, 0)) == crypto1_nonce_after(nonce, 96));
}

static void test_cards(void) {
  static const uint8_t ID[7] = {0x04, 0xA2, 0x3B, 0x1C, 0x5D, 0x6E, 0x80};
  static const struct { uint8_t sak, size; int id, units, user; } KINDS[] = {
      {0x00, 0, 7, 16, 12}, {0x00, 0x0B, 7, 20, 12}, {0x00, 0x0E, 7, 41, 32}, {0x00, 0x0F, 7, 45, 36},
      {0x00, 0x11, 7, 135, 126}, {0x00, 0x13, 7, 231, 222}, {0x09, 0, 4, 20, 14}, {0x08, 0, 4, 64, 47},
      {0x88, 0, 4, 64, 47}, {0x08, 0, 7, 64, 47}, {0x18, 0, 4, 256, 215}};
  all_keys = (NfcKeys){NFC_FACTORY_KEYS, NFC_FACTORY_KEY_COUNT};
  char text[NDEF_TEXT_MAX + 32];
  bool link;
  for (unsigned k = 0; k < sizeof KINDS / sizeof KINDS[0]; k++) {
    fake_reset(ID, KINDS[k].id, KINDS[k].sak, KINDS[k].size);
    NfcDump *d = &fake_card.d;
    CHECK(d->units == KINDS[k].units);
    int free_units = 0;
    for (int u = 0; u < d->units; u++) {
      if (nfc_can_write(d, u)) {
        free_units++;
        for (int i = 0; i < dump_unit_size(d); i++) {
          d->data[u * dump_unit_size(d) + i] = (uint8_t)rand();
        }
      }
    }
    CHECK(free_units == KINDS[k].user);

    CHECK(read_it(0) == JobDone);
    CHECK(dump_known_count(&seen) == seen.units && same_contents(&seen, d));
    CHECK(read_it(23) == JobDone); /* the same when the card keeps slipping away */
    CHECK(same_contents(&seen, d));

    /* Through a file, and onto a blank card of the same kind */
    CHECK(nfc_file_save("x", &seen));
    memset(&again, 0xEE, sizeof again);
    CHECK(nfc_file_load("x", &again));
    CHECK(same_contents(&seen, &again) && !memcmp(seen.known, again.known, sizeof seen.known));
    CHECK(!memcmp(&seen.card, &again.card, sizeof seen.card) && !memcmp(seen.version, again.version, 8));
    uint8_t other[7] = {0x04, 9, 8, 7, 6, 5, 4};
    for (int slip = 0; slip < 2; slip++) {
      fake_reset(other, KINDS[k].id, KINDS[k].sak, KINDS[k].size);
      static NfcDump blank;
      blank = *d;
      CHECK(write_it(&again, slip ? 31 : 0, JobDone) == 0);
      CHECK(fake_card.bad_writes == 0 && fake_card.writes >= KINDS[k].user);
      for (int u = 0; u < d->units; u++) { /* everything that isn't free space is untouched */
        int n = dump_unit_size(d);
        CHECK(!memcmp(&d->data[u * n], nfc_can_write(d, u) ? &again.data[u * n] : &blank.data[u * n], (size_t)n));
      }
    }
    int writes = fake_card.writes;
    CHECK(write_it(&again, 0, JobDone) == 0 && fake_card.writes == writes); /* already right: no wear */

    /* A link, then text over it, then nothing */
    seen.card = d->card;
    CHECK(nfc_identify(&CARD_RADIO, &seen) && nfc_compose(&seen, "bok-os.com/a?b=1", true));
    CHECK(write_it(&seen, 0, JobDone) == 0 && read_it(0) == JobDone);
    CHECK(nfc_find_text(&seen, text, &link) && link && !strcmp(text, "https://bok-os.com/a?b=1"));
    dump_prepare(&seen);
    CHECK(nfc_compose(&seen, "Hello!", false) && write_it(&seen, 0, JobDone) == 0 && read_it(0) == JobDone);
    CHECK(nfc_find_text(&seen, text, &link) && !link && !strcmp(text, "Hello!"));
    dump_prepare(&seen);
    CHECK(nfc_compose(&seen, NULL, false) && write_it(&seen, 0, JobDone) == 0 && read_it(0) == JobDone);
    CHECK(!nfc_find_text(&seen, text, &link) && fake_card.bad_writes == 0);
    int at = 0;
    for (int u = 0; u < seen.units; u++) {
      for (int i = 0; i < dump_unit_size(&seen) && nfc_can_write(&seen, u); i++, at++) {
        bool start = seen.kind == DumpClassic && u < 4; /* the directory is left alone */
        CHECK(start || seen.data[u * dump_unit_size(&seen) + i] == 0 || at < 3 + (seen.kind == DumpClassic ? 32 : 0));
      }
    }
  }

  /* A sector with somebody else's keys stays shut, and is reported, not guessed at */
  fake_reset(ID, 4, 0x08, 0);
  static const uint8_t SECRET[6] = {1, 2, 3, 4, 5, 6};
  memcpy(&fake_card.d.data[7 * 16], SECRET, 6);
  memcpy(&fake_card.d.data[7 * 16 + 10], SECRET, 6);
  CHECK(read_it(0) == JobDone && dump_known_count(&seen) == 60 && !dump_known(&seen, 4));
  CHECK(nfc_file_save("x", &seen) && nfc_file_load("x", &again) && dump_known_count(&again) == 60);
  dump_prepare(&seen);
  CHECK(nfc_compose(&seen, "secret?", false) && write_it(&seen, 0, JobDone) == 2 && fake_card.writes == 0);
  NfcKey more[2];
  memcpy(more[0], NFC_FACTORY_KEYS[0], 6);
  memcpy(more[1], SECRET, 6);
  all_keys = (NfcKeys){more, 2}; /* ...until its key is given */
  CHECK(read_it(0) == JobDone && dump_known_count(&seen) == 64);
  CHECK(!memcmp(&seen.data[7 * 16], &fake_card.d.data[7 * 16], 16));
  /* Only key B known, and it may not read key A's place */
  fake_card.d.data[7 * 16] = 0x99;
  memcpy(&fake_card.d.data[7 * 16 + 6], (const uint8_t[]){0x7F, 0x07, 0x88, 0x69}, 4); /* C3 and C2 set: B is hidden */
  CHECK(read_it(0) == JobDone && dump_known_count(&seen) == 63 && !dump_known(&seen, 7) && dump_known(&seen, 4));
  all_keys = (NfcKeys){NFC_FACTORY_KEYS, NFC_FACTORY_KEY_COUNT};

  /* Refusals */
  fake_reset(ID, 7, 0x00, 0x0F);
  fake_card.stuck = 1U << 1; /* pages 4 to 7 */
  seen.card = fake_card.d.card;
  CHECK(nfc_identify(&CARD_RADIO, &seen) && nfc_compose(&seen, "bok-os.com", true) && write_it(&seen, 0, JobDone) > 0);
  fake_reset(ID, 7, 0x00, 0x11);
  write_it(&seen, 0, JobRefused); /* NTAG213 contents on an NTAG215: its last pages are settings */
  CHECK(fake_card.writes == 0);
  fake_reset(ID, 4, 0x20, 0);
  CHECK(read_it(0) == JobRefused && seen.kind == DumpNone);
  CHECK(nfc_file_save("x", &seen) && nfc_file_load("x", &again) && again.kind == DumpNone && again.card.uid_len == 4);

  /* Composing */
  fake_reset(ID, 7, 0x00, 0);
  seen = fake_card.d;
  char big[NDEF_TEXT_MAX + 2];
  memset(big, 'x', sizeof big);
  big[40] = '\0';
  CHECK(!nfc_compose(&seen, big, false)); /* 48 bytes of room, 9 of them overhead */
  big[39] = '\0';
  CHECK(nfc_compose(&seen, big, false) == (39 + 10 <= 48));
  CHECK(!nfc_compose(&seen, "", false));
  /* As phones store it, for comparison: NFC Forum's URI and text records */
  static const uint8_t URI[] = {0x03, 0x0F, 0xD1, 0x01, 0x0B, 'U', 0x04, 'b', 'o', 'k', '-', 'o', 's', '.', 'c', 'o', 'm', 0xFE};
  CHECK(nfc_compose(&seen, "https://bok-os.com", true) && !memcmp(&seen.data[16], URI, sizeof URI));
  CHECK(nfc_compose(&seen, "tel:123", true) && seen.data[16 + 6] == 5);
  CHECK(nfc_compose(&seen, "https://www.a.b", true) && seen.data[16 + 6] == 2);

  /* Files that aren't what they seem must fail or load, but never misbehave */
  fake_reset(ID, 4, 0x08, 0);
  CHECK(read_it(0) == JobDone && nfc_file_save("x", &seen));
  static char good[sizeof disk];
  int good_len = disk_len;
  memcpy(good, disk, sizeof good);
  for (int i = 0; i < 3000; i++) {
    memcpy(disk, good, sizeof good);
    disk_len = rand() % 3 ? good_len : rand() % good_len;
    for (int n = rand() % 6; n > 0; n--) {
      disk[rand() % good_len] = (char)rand();
    }
    if (nfc_file_load("x", &again)) {
      CHECK(again.units <= 256 && again.card.uid_len <= 10);
      nfc_find_text(&again, text, &link);
    }
  }
  for (int i = 0; i < 20000; i++) { /* and random bytes on a card */
    fake_reset(ID, 7, 0x00, 0x0F);
    seen = fake_card.d;
    memset(seen.known, 0xFF, sizeof seen.known);
    for (int b = 16; b < 180; b++) {
      seen.data[b] = (uint8_t)(rand() % 4 ? rand() : (const uint8_t[]){0x03, 0xD1, 1, 'U', 'T', 0xFF, 0}[rand() % 7]);
    }
    nfc_find_text(&seen, text, &link);
  }
}

int main(void) {
  srand(7);
  test_str();
  test_nfc();
  test_crypto1();
  test_cards();
  test_settings();
  test_subghz();
  printf("%d checks, %d failed\n", checks, failures);
  return failures != 0;
}
