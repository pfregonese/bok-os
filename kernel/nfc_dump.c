#include "nfc_dump.h"
#include "crypto1.h"
#include <string.h>

const NfcKey NFC_FACTORY_KEYS[] = {
    {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}, /* how blank cards are delivered */
    {0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5}, /* public: the card's directory */
    {0xD3, 0xF7, 0xD3, 0xF7, 0xD3, 0xF7}, /* public: phone-readable contents */
    {0, 0, 0, 0, 0, 0},
    {0xB0, 0xB1, 0xB2, 0xB3, 0xB4, 0xB5}, /* early NXP samples */
};
const int NFC_FACTORY_KEY_COUNT = (int)(sizeof NFC_FACTORY_KEYS / sizeof NFC_FACTORY_KEYS[0]);

/* ---- layout ---- */

typedef struct {
  const char *name;
  uint8_t product, size; /* bytes 2 and 6 of the version answer */
  uint8_t pages, user_end; /* pages 4 to user_end - 1 are free to use */
} TagType;
static const TagType TAGS[] = {
    {"Ultralight", 0, 0, 16, 16}, /* the original: doesn't know the version command */
    {"Ultralight 11", 3, 0x0B, 20, 16},
    {"Ultralight 21", 3, 0x0E, 41, 36},
    {"NTAG213", 4, 0x0F, 45, 40},
    {"NTAG215", 4, 0x11, 135, 130},
    {"NTAG216", 4, 0x13, 231, 226},
};

static const TagType *tag_type(const NfcDump *d) {
  for (unsigned i = 1; i < sizeof TAGS / sizeof TAGS[0]; i++) {
    if (d->version[2] == TAGS[i].product && d->version[6] == TAGS[i].size) {
      return &TAGS[i];
    }
  }
  return &TAGS[0];
}

bool dump_known(const NfcDump *d, int u) {
  return u >= 0 && u < d->units && (d->known[u / 8] >> (u % 8) & 1U);
}

void dump_set(NfcDump *d, int u, const uint8_t *bytes) {
  if (u >= 0 && u < d->units) {
    int size = dump_unit_size(d);
    memcpy(&d->data[u * size], bytes, (size_t)size);
    d->known[u / 8] |= (uint8_t)(1U << (u % 8));
  }
}

int dump_known_count(const NfcDump *d) {
  int n = 0;
  for (int u = 0; u < d->units; u++) {
    n += dump_known(d, u);
  }
  return n;
}

bool dump_prepare(NfcDump *d) {
  memset(d->known, 0, sizeof d->known);
  memset(d->data, 0, sizeof d->data);
  d->kind = DumpClassic;
  switch (d->card.sak) {
  case 0x09:
    d->units = 20;
    break;
  case 0x08:
  case 0x88:
    d->units = 64;
    break;
  case 0x18:
    d->units = 256;
    break;
  case 0x00:
    d->kind = DumpTag;
    d->units = tag_type(d)->pages;
    break;
  default:
    d->kind = DumpNone;
    d->units = 0;
    return false;
  }
  return true;
}

const char *dump_name(const NfcDump *d) {
  return d->kind == DumpTag ? tag_type(d)->name : iso14443a_describe(&d->card);
}

/* 4 blocks a sector, except that the second half of a 4K card has 16. */
int classic_sector_of(int b) {
  return b < 128 ? b / 4 : 32 + (b - 128) / 16;
}
static int sector_first(int s) {
  return s < 32 ? s * 4 : 128 + (s - 32) * 16;
}
static int sector_blocks(int s) {
  return s < 32 ? 4 : 16;
}
int classic_sectors(const NfcDump *d) {
  return classic_sector_of(d->units - 1) + 1;
}
bool classic_is_trailer(int b) {
  return b < 128 ? b % 4 == 3 : b % 16 == 15;
}

bool nfc_can_write(const NfcDump *d, int u) {
  if (d->kind == DumpTag) {
    return u >= 4 && u < tag_type(d)->user_end;
  }
  return d->kind == DumpClassic && u >= 1 && u < d->units && !classic_is_trailer(u);
}

/* ---- frames: bytes with parity, scrambled or not, packed 9 bits to a byte ---- */

#define FRAME_MAX 18 /* bytes: 16 and a CRC */
#define BITS(n) ((n) * 9)

static uint32_t odd(uint8_t v) { /* the parity bit that makes the number of ones odd */
  v ^= v >> 4;
  return ~(0x6996U >> (v & 15U)) & 1U;
}

static void put_bit(uint8_t *out, int at, uint32_t bit) {
  if (at % 8 == 0) {
    out[at / 8] = 0;
  }
  out[at / 8] |= (uint8_t)((bit & 1U) << (at % 8));
}
static uint32_t get_bit(const uint8_t *in, int at) {
  return in[at / 8] >> (at % 8) & 1U;
}

static int pack(Crypto1 *c, const uint8_t *bytes, int len, uint8_t *out) {
  int at = 0;
  for (int i = 0; i < len; i++) {
    for (int b = 0; b < 8; b++) {
      put_bit(out, at++, (uint32_t)bytes[i] >> b ^ (c ? crypto1_bit(c, 0) : 0));
    }
    put_bit(out, at++, odd(bytes[i]) ^ (c ? crypto1_peek(c) : 0));
  }
  return at;
}

static bool unpack(Crypto1 *c, const uint8_t *in, int len, uint8_t *bytes) {
  bool good = true;
  int at = 0;
  for (int i = 0; i < len; i++) {
    uint32_t v = 0;
    for (int b = 0; b < 8; b++) {
      v |= (get_bit(in, at++) ^ (c ? crypto1_bit(c, 0) : 0)) << b;
    }
    bytes[i] = (uint8_t)v;
    good = (get_bit(in, at++) ^ (c ? crypto1_peek(c) : 0)) == odd((uint8_t)v) && good;
  }
  return good;
}

/* Sends a command (the CRC is added here) and returns bits received, still packed. */
static int command(const NfcRadio *r, Crypto1 *c, const uint8_t *tx, int len, uint8_t *rx, uint32_t timeout) {
  uint8_t frame[FRAME_MAX], packed[FRAME_MAX * 9 / 8 + 2];
  memcpy(frame, tx, (size_t)len);
  uint16_t crc = iso14443a_crc(frame, len);
  frame[len] = (uint8_t)crc;
  frame[len + 1] = (uint8_t)(crc >> 8);
  int bits = pack(c, frame, len + 2, packed);
  return r->bits(packed, bits, rx, BITS(FRAME_MAX), timeout);
}

/* ...and expects `want` bytes and a CRC back. */
static bool ask(const NfcRadio *r, Crypto1 *c, const uint8_t *tx, int len, uint8_t *out, int want) {
  uint8_t rx[FRAME_MAX * 9 / 8 + 2], bytes[FRAME_MAX];
  if (command(r, c, tx, len, rx, 6000) != BITS(want + 2) || !unpack(c, rx, want + 2, bytes)) {
    return false;
  }
  uint16_t crc = iso14443a_crc(bytes, want);
  if (bytes[want] != (crc & 0xFFU) || bytes[want + 1] != crc >> 8) {
    return false;
  }
  memcpy(out, bytes, (size_t)want);
  return true;
}

/* ...and expects a 4-bit "yes". Cards take up to 10ms to store something. */
static bool tell(const NfcRadio *r, Crypto1 *c, const uint8_t *tx, int len) {
  uint8_t rx[FRAME_MAX * 9 / 8 + 2];
  if (command(r, c, tx, len, rx, 20000) != 4) {
    return false;
  }
  uint32_t v = 0;
  for (int b = 0; b < 4; b++) {
    v |= (get_bit(rx, b) ^ (c ? crypto1_bit(c, 0) : 0)) << b;
  }
  return v == 0xAU;
}

/* Wakes this particular card. A card interrupted half way ignores the first attempt. */
static bool pick_up(const NfcRadio *r, const NfcCard *want) {
  NfcCard c;
  for (int i = 0; i < 3; i++) {
    if (iso14443a_select(r, &c) == CardFound) {
      return c.uid_len == want->uid_len && memcmp(c.uid, want->uid, c.uid_len) == 0 && c.sak == want->sak;
    }
  }
  return false;
}

/* ---- MIFARE Classic ---- */

static uint32_t le32(const uint8_t *p) {
  return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* Both sides prove they know the key, and from then on everything is scrambled. */
static bool authenticate(const NfcRadio *r, Crypto1 *c, const NfcCard *card, int block, int which, const uint8_t *key) {
  static uint32_t ours = 0x6B6F4221U;
  uint8_t tx[9] = {(uint8_t)(0x60 + which), (uint8_t)block}, rx[FRAME_MAX * 9 / 8 + 2], b[4];
  if (command(r, NULL, tx, 2, rx, 6000) != BITS(4) || !unpack(NULL, rx, 4, b)) {
    return false;
  }
  uint32_t nonce = le32(b);
  crypto1_init(c, key);
  crypto1_word(c, nonce ^ le32(&card->uid[card->uid_len - 4]));

  ours = ours * 1664525U + 1013904223U;
  uint32_t word[2] = {ours, crypto1_nonce_after(nonce, 64)};
  int at = 0;
  for (int w = 0; w < 2; w++) {
    for (int i = 0; i < 4; i++) {
      uint8_t v = (uint8_t)(word[w] >> (8 * i));
      for (int k = 0; k < 8; k++) { /* our random number also goes into the cipher */
        put_bit(tx, at++, (uint32_t)v >> k ^ crypto1_bit(c, w == 0 ? (uint32_t)v >> k : 0));
      }
      put_bit(tx, at++, odd(v) ^ crypto1_peek(c));
    }
  }
  return r->bits(tx, at, rx, BITS(FRAME_MAX), 6000) == BITS(4) && unpack(c, rx, 4, b) &&
         le32(b) == crypto1_nonce_after(nonce, 96);
}

static bool read_block(const NfcRadio *r, Crypto1 *c, int block, uint8_t *out) {
  uint8_t tx[2] = {0x30, (uint8_t)block};
  return ask(r, c, tx, 2, out, 16);
}

static bool write_block(const NfcRadio *r, Crypto1 *c, int block, const uint8_t *data) {
  uint8_t tx[2] = {0xA0, (uint8_t)block};
  return tell(r, c, tx, 2) && tell(r, c, data, 16);
}

typedef enum { KeyWorks, KeyNone, KeyLost } KeyResult;

/* Opens the sector with key A (which = 0) or B (1), trying the one that worked last first. */
static KeyResult open_sector(NfcJob *job, const NfcRadio *r, const NfcCard *card, const NfcKeys *keys, Crypto1 *c, int which, int from) {
  for (int i = from; i < keys->count; i++) {
    int k = (job->best[which] + i) % keys->count;
    if (!pick_up(r, card)) {
      return KeyLost;
    }
    if (authenticate(r, c, card, sector_first(job->at), which, keys->list[k])) {
      job->best[which] = k;
      return KeyWorks;
    }
  }
  /* The last refusal might have been the card leaving. */
  return pick_up(r, card) ? KeyNone : KeyLost;
}

/* In these three settings the card shows key B to anyone who knows key A. */
static bool key_b_readable(const uint8_t *trailer) {
  uint32_t c1 = trailer[7] >> 7 & 1U, c2 = trailer[8] >> 3 & 1U, c3 = trailer[8] >> 7 & 1U;
  return !c1 && !(c2 && c3);
}

static JobState read_sector(NfcJob *job, const NfcRadio *r, const NfcKeys *keys) {
  NfcDump *d = job->dump;
  int first = sector_first(job->at), blocks = sector_blocks(job->at), last = first + blocks - 1;
  uint8_t trailer[16] = {0}, block[16];
  bool have_trailer = false, have_key[2] = {false, false};
  for (int which = 0; which < 2; which++) {
    bool complete = have_trailer && have_key[1];
    for (int b = first; b < last && complete; b++) {
      complete = dump_known(d, b);
    }
    if (complete) {
      break;
    }
    Crypto1 c;
    KeyResult k = open_sector(job, r, &d->card, keys, &c, which, 0);
    if (k == KeyLost) {
      return JobLost;
    }
    if (k == KeyNone) {
      continue;
    }
    have_key[which] = true;
    memcpy(&trailer[which ? 10 : 0], keys->list[job->best[which]], 6);
    for (int b = first; b <= last; b++) {
      if (b == last ? have_trailer : dump_known(d, b)) {
        continue;
      }
      if (read_block(r, &c, b, block)) {
        if (b < last) {
          dump_set(d, b, block);
          continue;
        }
        have_trailer = true;
        memcpy(&trailer[6], &block[6], 4);
        if (!have_key[1] && key_b_readable(block)) {
          memcpy(&trailer[10], &block[10], 6);
          have_key[1] = true;
        }
      } else if (open_sector(job, r, &d->card, keys, &c, which, 0) != KeyWorks) { /* a refusal ends the session */
        return JobLost;
      }
    }
  }
  if (have_trailer && have_key[0] && have_key[1]) {
    dump_set(d, last, trailer);
  }
  return JobWorking;
}

static JobState write_sector(NfcJob *job, const NfcRadio *r, const NfcCard *card, const NfcKeys *keys) {
  NfcDump *d = job->dump;
  int first = sector_first(job->at), blocks = sector_blocks(job->at);
  uint16_t todo = 0;
  for (int i = 0; i < blocks; i++) {
    if (nfc_can_write(d, first + i) && dump_known(d, first + i)) {
      todo |= (uint16_t)(1U << i);
    }
  }
  for (int which = 0; which < 2 && (todo & ~job->finished); which++) {
    Crypto1 c;
    KeyResult k = open_sector(job, r, card, keys, &c, which, 0);
    if (k == KeyLost) {
      return JobLost;
    }
    for (int i = 0; i < blocks && k == KeyWorks; i++) {
      if (!(todo & ~job->finished & 1U << i)) {
        continue;
      }
      const uint8_t *want = &d->data[(first + i) * 16];
      uint8_t now[16];
      bool right = read_block(r, &c, first + i, now);
      if (right && memcmp(now, want, 16) != 0) {
        right = write_block(r, &c, first + i, want) && read_block(r, &c, first + i, now) && memcmp(now, want, 16) == 0;
      }
      if (right) {
        job->finished |= (uint16_t)(1U << i);
      } else if (open_sector(job, r, card, keys, &c, which, 0) != KeyWorks) {
        return JobLost;
      }
    }
  }
  for (int i = 0; i < blocks; i++) {
    job->missed += todo & ~job->finished & 1U << i ? 1 : 0;
  }
  job->finished = 0;
  return JobWorking;
}

/* ---- tags ---- */

static bool read_pages(const NfcRadio *r, int page, uint8_t *out) { /* always four at once */
  uint8_t tx[2] = {0x30, (uint8_t)page};
  return ask(r, NULL, tx, 2, out, 16);
}

bool nfc_identify(const NfcRadio *r, NfcDump *d) {
  memset(d->version, 0, sizeof d->version);
  if (d->card.sak == 0x00) {
    /* A tag that doesn't know this command says nothing and has to be woken again, and so does
     * one that moved: only believe the silence if it happens twice. */
    static const uint8_t VERSION[1] = {0x60};
    bool told = false;
    for (int i = 0; i < 2 && !told; i++) {
      if (!pick_up(r, &d->card)) {
        return false;
      }
      told = ask(r, NULL, VERSION, 1, d->version, 8);
    }
    if (!told && !pick_up(r, &d->card)) {
      return false;
    }
  }
  return dump_prepare(d);
}

static JobState read_group(NfcJob *job, const NfcRadio *r) {
  NfcDump *d = job->dump;
  uint8_t pages[16];
  bool good = false;
  for (int i = 0; i < 2 && !good; i++) {
    if (!pick_up(r, &d->card)) {
      return JobLost;
    }
    good = read_pages(r, job->at * 4, pages);
  }
  if (!good && !pick_up(r, &d->card)) {
    return JobLost;
  }
  for (int i = 0; i < 4 && good; i++) { /* past the end it starts over at page 0: dump_set ignores those */
    dump_set(d, job->at * 4 + i, &pages[i * 4]);
  }
  return JobWorking;
}

static JobState write_group(NfcJob *job, const NfcRadio *r, const NfcCard *card) {
  NfcDump *d = job->dump;
  for (int p = job->at * 4; p < job->at * 4 + 4; p++) {
    if (!nfc_can_write(d, p) || !dump_known(d, p) || (job->finished >> (p % 4) & 1U)) {
      continue;
    }
    const uint8_t *want = &d->data[p * 4];
    uint8_t now[16];
    bool right = false;
    for (int i = 0; i < 2 && !right; i++) {
      if (!pick_up(r, card)) {
        return JobLost;
      }
      right = read_pages(r, p, now) && memcmp(now, want, 4) == 0;
      if (!right) {
        uint8_t tx[6] = {0xA2, (uint8_t)p, want[0], want[1], want[2], want[3]};
        right = pick_up(r, card) && tell(r, NULL, tx, 6) && read_pages(r, p, now) && memcmp(now, want, 4) == 0;
      }
    }
    if (!right) {
      if (!pick_up(r, card)) {
        return JobLost;
      }
      job->missed++;
    }
    job->finished |= (uint16_t)(1U << (p % 4));
  }
  job->finished = 0;
  return JobWorking;
}

/* ---- jobs ---- */

static int job_total(const NfcDump *d) {
  return d->kind == DumpTag ? (d->units + 3) / 4 : classic_sectors(d);
}

static NfcCard target; /* only one job runs at a time */

void nfc_read_begin(NfcJob *job, NfcDump *d) {
  *job = (NfcJob){.dump = d, .total = 1};
}

JobState nfc_read_step(NfcJob *job, const NfcRadio *r, const NfcKeys *keys) {
  NfcDump *d = job->dump;
  if (!job->identified) {
    if (!nfc_identify(r, d)) {
      return d->kind == DumpNone && d->card.sak != 0x00 ? JobRefused : JobLost;
    }
    job->identified = true;
    job->total = job_total(d);
    return JobWorking;
  }
  if (job->at < job->total) {
    JobState s = d->kind == DumpTag ? read_group(job, r) : read_sector(job, r, keys);
    if (s != JobWorking) {
      return s;
    }
    job->at++;
  }
  job->missed = d->units - dump_known_count(d);
  return job->at < job->total ? JobWorking : JobDone;
}

void nfc_write_begin(NfcJob *job, NfcDump *from, const NfcCard *card) {
  *job = (NfcJob){.dump = from, .total = job_total(from)};
  target = *card;
}

JobState nfc_write_step(NfcJob *job, const NfcRadio *r, const NfcKeys *keys) {
  NfcDump *d = job->dump;
  if (!job->identified) {
    /* The same kind and size only: pages that are free on one are settings on another. */
    static NfcDump it;
    it.card = target;
    if (!nfc_identify(r, &it)) {
      return it.card.sak != 0x00 ? JobRefused : JobLost;
    }
    if (it.kind != d->kind || it.units != d->units) {
      return JobRefused;
    }
    job->identified = true;
    return JobWorking;
  }
  if (job->at < job->total) {
    JobState s = d->kind == DumpTag ? write_group(job, r, &target) : write_sector(job, r, &target, keys);
    if (s != JobWorking) {
      return s;
    }
    job->at++;
  }
  return job->at < job->total ? JobWorking : JobDone;
}

/* ---- text and links ---- */

/* The nth byte of the space that is free to use. On MIFARE Classic it starts at sector 1. */
static int place(const NfcDump *d, int n) {
  if (d->kind == DumpTag) {
    int at = 16 + n;
    return nfc_can_write(d, at / 4) ? at : -1;
  }
  for (int b = 4; b < d->units; b++) {
    if (!classic_is_trailer(b)) {
      if (n < 16) {
        return b * 16 + n;
      }
      n -= 16;
    }
  }
  return -1;
}

static const char *const PREFIX[] = {"", "http://www.", "https://www.", "http://", "https://", "tel:", "mailto:"};
#define PREFIXES ((int)(sizeof PREFIX / sizeof PREFIX[0]))

static bool starts(const char *s, const char *with) {
  return strlen(s) >= strlen(with) && memcmp(s, with, strlen(with)) == 0;
}

bool nfc_compose(NfcDump *d, const char *text, bool link) {
  uint8_t out[NDEF_TEXT_MAX + 16] = {0x03, 0x00, 0xFE}; /* an empty message, and the end */
  int n = 3;
  memset(d->known, 0, sizeof d->known);
  memset(d->data, 0, sizeof d->data);
  if (text) {
    int code = 0;
    bool has_scheme = false;
    for (int i = 1; link && i < PREFIXES; i++) {
      if (starts(text, PREFIX[i]) && strlen(PREFIX[i]) > strlen(PREFIX[code])) {
        code = i;
      }
    }
    for (const char *p = text; *p; p++) {
      has_scheme = has_scheme || starts(p, "://");
    }
    const char *rest = text + strlen(PREFIX[code]);
    if (link && code == 0 && !has_scheme) {
      code = 4; /* "bok-os.com" means https://bok-os.com */
    }
    int len = (int)strlen(rest), head = link ? 1 : 3;
    if (len == 0 || len > NDEF_TEXT_MAX) {
      return false;
    }
    n = 0;
    out[n++] = 0x03;
    out[n++] = (uint8_t)(4 + head + len);
    out[n++] = 0xD1; /* one short record of a well-known type */
    out[n++] = 1;
    out[n++] = (uint8_t)(head + len);
    out[n++] = link ? 'U' : 'T';
    if (link) {
      out[n++] = (uint8_t)code;
    } else {
      out[n++] = 2;
      out[n++] = 'e';
      out[n++] = 'n';
    }
    memcpy(&out[n], rest, (size_t)len);
    n += len;
    out[n++] = 0xFE;
  }
  int size = dump_unit_size(d);
  for (int i = 0; text ? i < n : place(d, i) >= 0; i++) { /* an empty card is cleared to the end */
    int at = place(d, i);
    if (at < 0) {
      return false;
    }
    d->data[at] = i < n ? out[i] : 0;
    d->known[at / size / 8] |= (uint8_t)(1U << (at / size % 8));
  }
  return true;
}

static int user_byte(const NfcDump *d, int n) {
  int at = place(d, n);
  return at >= 0 && dump_known(d, at / dump_unit_size(d)) ? d->data[at] : -1;
}

bool nfc_find_text(const NfcDump *d, char *out, bool *link) {
  out[0] = '\0';
  int at = 0, type;
  while ((type = user_byte(d, at)) != 0x03) { /* skip whatever comes before the message */
    int len = type > 0 && type != 0xFE ? user_byte(d, at + 1) : 0;
    if (type < 0 || type == 0xFE || len < 0 || len == 0xFF || at > DUMP_BYTES) {
      return false;
    }
    at += type == 0 ? 1 : 2 + len;
  }
  at += user_byte(d, at + 1) == 0xFF ? 4 : 2;
  int flags = user_byte(d, at), type_len = user_byte(d, at + 1), len = user_byte(d, at + 2);
  if (flags < 0 || type_len != 1 || len < 1 || (flags & 0x1F) != 0x11) { /* short, well known, no ID */
    return false;
  }
  type = user_byte(d, at + 3);
  int first = user_byte(d, at + 4), skip;
  if (type == 'U' && first >= 0) {
    *link = true;
    memcpy(out, PREFIX[first < PREFIXES ? first : 0], strlen(PREFIX[first < PREFIXES ? first : 0]) + 1);
    skip = 1;
  } else if (type == 'T' && first >= 0) {
    *link = false;
    skip = 1 + (first & 0x3F); /* the language */
  } else {
    return false;
  }
  int n = (int)strlen(out);
  for (int i = skip; i < len && n < NDEF_TEXT_MAX + 30; i++) {
    int v = user_byte(d, at + 4 + i);
    if (v < 0) {
      return false;
    }
    out[n++] = (char)(v >= ' ' && v < 127 ? v : '?');
  }
  out[n] = '\0';
  return n > 0;
}
