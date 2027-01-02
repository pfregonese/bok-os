#pragma once
#include "iso14443a.h"

/* What is stored on a card, and the jobs that read and write it. Pure logic over NfcRadio.
 *
 * Two families: "tags" (MIFARE Ultralight and NTAG stickers, pages of 4 bytes) and MIFARE
 * Classic (blocks of 16 bytes in sectors, each opened with a password of 6 bytes, called a
 * key). Only keys passed in are tried: nothing here works out a key it wasn't given. */

typedef enum { DumpNone, DumpTag, DumpClassic } DumpKind;
#define DUMP_BYTES 4096

typedef struct {
  NfcCard card;
  DumpKind kind;
  int units;          /* pages or blocks */
  uint8_t version[8]; /* tags: what they say about themselves, zeros if nothing */
  uint8_t known[32];  /* one bit per page or block */
  uint8_t data[DUMP_BYTES];
} NfcDump;

static inline int dump_unit_size(const NfcDump *d) { return d->kind == DumpTag ? 4 : 16; }
bool dump_known(const NfcDump *d, int unit);
void dump_set(NfcDump *d, int unit, const uint8_t *bytes);
int dump_known_count(const NfcDump *d);

/* Sets kind and units from the card's answers (tags: also needs d->version), and forgets the
 * contents. False if this kind can only show its ID. */
bool dump_prepare(NfcDump *d);
/* "NTAG213", "MIFARE Classic 1K"... */
const char *dump_name(const NfcDump *d);
/* MIFARE Classic's layout */
int classic_sectors(const NfcDump *d);
int classic_sector_of(int block);
bool classic_is_trailer(int block); /* holds the sector's keys and rules */

typedef uint8_t NfcKey[6];
typedef struct {
  const NfcKey *list;
  int count;
} NfcKeys;
extern const NfcKey NFC_FACTORY_KEYS[];
extern const int NFC_FACTORY_KEY_COUNT;

typedef enum {
  JobWorking,
  JobDone,
  JobLost,    /* card moved away: call step again to carry on when it's back */
  JobRefused, /* not a card this can be written to */
} JobState;

typedef struct {
  NfcDump *dump;
  int at, total;  /* sectors, or groups of pages */
  int missed;     /* blocks or pages that couldn't be read, or written */
  bool identified;
  uint16_t finished; /* blocks or pages of the current step already dealt with */
  int best[2];    /* the keys that worked last, tried first */
} NfcJob;

/* Reading: dump->card must be set. Each step takes up to a few tenths of a second. */
void nfc_read_begin(NfcJob *job, NfcDump *dump);
JobState nfc_read_step(NfcJob *job, const NfcRadio *radio, const NfcKeys *keys);

/* Asks a card what it is: fills in kind, units and version. */
bool nfc_identify(const NfcRadio *radio, NfcDump *d);

/* Writing: puts what is known in `from` onto the card `target`, reading back everything it
 * writes. Never touches a card's ID, lock bits, passwords or settings. */
void nfc_write_begin(NfcJob *job, NfcDump *from, const NfcCard *target);
JobState nfc_write_step(NfcJob *job, const NfcRadio *radio, const NfcKeys *keys);
bool nfc_can_write(const NfcDump *d, int unit);

/* ---- text and links, in the format phones read (NDEF) ---- */
#define NDEF_TEXT_MAX 120
/* d must be identified or prepared. NULL text makes an empty card. False if it doesn't fit. */
bool nfc_compose(NfcDump *d, const char *text, bool link);
/* Finds the first text or link. out: NDEF_TEXT_MAX + 32 bytes. */
bool nfc_find_text(const NfcDump *d, char *out, bool *link);

/* ---- kernel/nfc_file.c: the official firmware's .nfc files ---- */
bool nfc_file_save(const char *path, const NfcDump *d);
bool nfc_file_load(const char *path, NfcDump *d);
