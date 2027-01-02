/* A pretend card for the tests, the simulator and the website: it answers bit by bit as a real
 * MIFARE Classic or NTAG would, scrambling included, and notes any write that should never
 * happen. */
#include "crypto1.h"
#include "nfc_dump.h"
#include <string.h>

typedef struct {
  NfcDump d; /* what is stored; d.card.sak 0x00 is a tag, 0x08 and so on MIFARE Classic */
  bool here;
  int leave_after;     /* gone after this many exchanges; 0 = stays */
  uint64_t stuck;      /* Classic: sectors, tags: groups of 4 pages that refuse writes */
  int writes, bad_writes, exchanges;
  int state;           /* 0 resting, 1 awake, 2 selected, 3 key check, 4 unlocked */
  int level, block, writing;
  bool with_b;
  uint32_t nonce;
  Crypto1 c;
} FakeCard;
static FakeCard fake_card;

static bool fake_present(void) {
  FakeCard *f = &fake_card;
  if (f->here && f->leave_after && --f->leave_after == 0) {
    f->here = false;
  }
  f->exchanges++;
  f->state = f->here ? f->state : 0;
  return f->here;
}

static void fake_reset(const uint8_t *uid, int uid_len, uint8_t sak, uint8_t size) {
  memset(&fake_card, 0, sizeof fake_card);
  NfcDump *d = &fake_card.d;
  memcpy(d->card.uid, uid, (size_t)uid_len);
  d->card.uid_len = (uint8_t)uid_len;
  d->card.sak = sak;
  d->card.atqa[0] = uid_len == 7 ? 0x44 : 0x04;
  if (size) {
    memcpy(d->version, (const uint8_t[]){0, 4, size == 0x0B || size == 0x0E ? 3 : 4, 2, 1, 0, size, 3}, 8);
  }
  dump_prepare(d);
  fake_card.here = true;
  fake_card.nonce = 0x3C5A91E7U;
  if (d->kind == DumpTag) {
    memcpy(d->data, uid, 3);
    memcpy(&d->data[4], &uid[3], 4);
    memcpy(&d->data[12], (const uint8_t[]){0xE1, 0x10, 0x12, 0}, 4);
  }
  for (int b = 0; d->kind == DumpClassic && b < d->units; b++) {
    if (classic_is_trailer(b)) { /* as delivered */
      memset(&d->data[b * 16], 0xFF, 16);
      memcpy(&d->data[b * 16 + 6], (const uint8_t[]){0xFF, 0x07, 0x80, 0x69}, 4);
    }
  }
  memcpy(d->data, uid, d->kind == DumpClassic ? 4 : 0);
}

static int fake_card_wake(uint8_t *rx, int max) {
  (void)max;
  if (!fake_present()) {
    return 0;
  }
  if (fake_card.state > 1) { /* busy: takes this for noise and goes back to rest */
    fake_card.state = 0;
    return 0;
  }
  fake_card.state = 1;
  fake_card.level = 0;
  memcpy(rx, fake_card.d.card.atqa, 2);
  return 2;
}

static int fake_card_exchange(const uint8_t *tx, int len, bool anticollision, uint8_t *rx, int max) {
  (void)anticollision, (void)max;
  FakeCard *f = &fake_card;
  const NfcCard *c = &f->d.card;
  if (!fake_present() || f->state != 1 || tx[0] != 0x93 + 2 * f->level) {
    f->state = 0;
    return 0;
  }
  uint8_t part[5];
  bool last = c->uid_len == 4 + 3 * f->level;
  part[0] = 0x88;
  memcpy(last ? part : part + 1, c->uid + 3 * f->level, last ? 4 : 3);
  part[4] = part[0] ^ part[1] ^ part[2] ^ part[3];
  if (len == 2) {
    memcpy(rx, part, 5);
    return 5;
  }
  if (memcmp(tx + 2, part, 5)) {
    f->state = 0;
    return 0;
  }
  rx[0] = last ? c->sak : 0x04;
  uint16_t crc = iso14443a_crc(rx, 1);
  rx[1] = (uint8_t)crc;
  rx[2] = (uint8_t)(crc >> 8);
  f->level++;
  f->state = last ? 2 : 1;
  return 3;
}

static uint32_t fake_odd(uint32_t v) {
  uint32_t p = 1;
  for (; v; v >>= 1) {
    p ^= v & 1;
  }
  return p;
}

static int fake_send(const uint8_t *bytes, int len, bool scrambled, uint8_t *rx) {
  Crypto1 *c = scrambled ? &fake_card.c : NULL;
  int at = 0;
  memset(rx, 0, (size_t)(len * 9 + 7) / 8);
  for (int i = 0; i < len; i++) {
    for (int b = 0; b < 9; b++, at++) {
      uint32_t bit = b < 8 ? (uint32_t)bytes[i] >> b & 1 : fake_odd(bytes[i]);
      bit ^= !c ? 0 : b < 8 ? crypto1_bit(c, 0) : crypto1_peek(c);
      rx[at / 8] |= (uint8_t)(bit << (at % 8));
    }
  }
  return at;
}

static int fake_send_crc(const uint8_t *bytes, int len, bool scrambled, uint8_t *rx) {
  uint8_t b[20];
  memcpy(b, bytes, (size_t)len);
  uint16_t crc = iso14443a_crc(b, len);
  b[len] = (uint8_t)crc;
  b[len + 1] = (uint8_t)(crc >> 8);
  return fake_send(b, len + 2, scrambled, rx);
}

static int fake_ack(uint32_t v, bool scrambled, uint8_t *rx) {
  rx[0] = 0;
  for (int b = 0; b < 4; b++) {
    rx[0] |= (uint8_t)(((v >> b & 1) ^ (scrambled ? crypto1_bit(&fake_card.c, 0) : 0)) << b);
  }
  return 4;
}

static uint32_t fake_le(const uint8_t *p) {
  return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int fake_card_bits(const uint8_t *tx, int n, uint8_t *rx, int max, uint32_t timeout_us) {
  (void)max, (void)timeout_us;
  FakeCard *f = &fake_card;
  NfcDump *d = &f->d;
  uint8_t in[24];
  int len = n / 9;
  bool scrambled = f->state == 4;
  if (!fake_present() || f->state < 2 || n % 9 || len > 20) {
    f->state = 0;
    return 0;
  }
  for (int i = 0, at = 0; i < len; i++) {
    uint32_t v = 0;
    for (int b = 0; b < 8; b++, at++) {
      uint32_t bit = tx[at / 8] >> (at % 8) & 1;
      if (f->state == 3) { /* the reader's random number goes into the cipher */
        bit ^= crypto1_peek(&f->c);
        crypto1_bit(&f->c, i < 4 ? bit : 0);
      } else if (scrambled) {
        bit ^= crypto1_bit(&f->c, 0);
      }
      v |= bit << b;
    }
    in[i] = (uint8_t)v;
    uint32_t parity = (tx[at / 8] >> (at % 8) & 1) ^ (f->state >= 3 ? crypto1_peek(&f->c) : 0);
    at++;
    if (parity != fake_odd(v)) {
      f->state = 0;
      return 0;
    }
  }
  if (f->state == 3) {
    if (len != 8 || fake_le(in + 4) != crypto1_nonce_after(f->nonce, 64)) {
      f->state = 0;
      return 0;
    }
    uint32_t a = crypto1_nonce_after(f->nonce, 96);
    f->state = 4;
    return fake_send((const uint8_t[]){(uint8_t)a, (uint8_t)(a >> 8), (uint8_t)(a >> 16), (uint8_t)(a >> 24)}, 4, true, rx);
  }
  uint16_t crc = len > 2 ? iso14443a_crc(in, len - 2) : 0;
  if (len < 3 || in[len - 2] != (crc & 0xFF) || in[len - 1] != crc >> 8) {
    f->state = 0;
    return 0;
  }
  if (f->writing) { /* MIFARE Classic's second half of a write */
    int b = f->writing;
    f->writing = 0;
    if (len != 18) {
      f->state = 0;
      return fake_ack(1, true, rx);
    }
    memcpy(&d->data[b * 16], in, 16);
    f->writes++;
    return fake_ack(0xA, true, rx);
  }
  if (d->kind == DumpTag) {
    if (in[0] == 0x60 && d->version[1]) {
      return fake_send_crc(d->version, 8, false, rx);
    }
    if (in[0] == 0x30 && in[1] < d->units) {
      uint8_t out[16];
      for (int i = 0; i < 4; i++) {
        memcpy(&out[i * 4], &d->data[(in[1] + i) % d->units * 4], 4);
      }
      return fake_send_crc(out, 16, false, rx);
    }
    if (in[0] == 0xA2 && len == 8 && in[1] < d->units && !(f->stuck >> (in[1] / 4) & 1)) {
      f->bad_writes += !nfc_can_write(d, in[1]);
      f->writes++;
      memcpy(&d->data[in[1] * 4], &in[2], 4);
      return fake_ack(0xA, false, rx);
    }
    f->state = 0;
    return in[0] == 0x60 ? 0 : fake_ack(0, false, rx);
  }
  int b = in[1];
  const uint8_t *trailer = &d->data[(b < 128 ? b | 3 : b | 15) * 16];
  if ((in[0] == 0x60 || in[0] == 0x61) && !scrambled && b < d->units) {
    f->nonce = crypto1_nonce_after(f->nonce, 77);
    f->with_b = in[0] == 0x61;
    f->block = b;
    crypto1_init(&f->c, trailer + (f->with_b ? 10 : 0));
    crypto1_word(&f->c, f->nonce ^ fake_le(&d->card.uid[d->card.uid_len - 4]));
    f->state = 3;
    uint32_t v = f->nonce;
    return fake_send((const uint8_t[]){(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)}, 4, false, rx);
  }
  bool shows_b = !(trailer[7] >> 7 & 1) && !((trailer[8] >> 3 & 1) && (trailer[8] >> 7 & 1));
  bool allowed = scrambled && classic_sector_of(b) == classic_sector_of(f->block) && !(f->with_b && shows_b);
  if (allowed && in[0] == 0x30) {
    uint8_t out[16];
    memcpy(out, &d->data[b * 16], 16);
    if (classic_is_trailer(b)) {
      memset(out, 0, 6);
      memset(out + 10, 0, shows_b ? 0 : 6);
    }
    return fake_send_crc(out, 16, true, rx);
  }
  if (allowed && in[0] == 0xA0 && !(f->stuck >> classic_sector_of(b) & 1)) {
    f->bad_writes += b == 0 || classic_is_trailer(b);
    f->writing = b;
    return fake_ack(0xA, true, rx);
  }
  f->state = 0;
  return scrambled ? fake_ack(4, true, rx) : 0;
}

#define FAKE_CARD_RADIO {fake_card_wake, fake_card_exchange, fake_card_bits}
