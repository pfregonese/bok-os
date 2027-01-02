/* Reads and writes cards as the official firmware's .nfc files, so they work in both: see
 * documentation/file_formats/NfcFileFormats.md in flipperdevices/flipperzero-firmware. */
#include "nfc_dump.h"
#include "storage.h"
#include "str.h"
#include <string.h>

#define LINE_MAX 160

static char text[LINE_MAX * 4]; /* written out when nearly full */
static bool failed;

static void flush(void) {
  failed = (text[0] && !storage_append(text, (int)strlen(text))) || failed;
  text[0] = '\0';
}

static void add_hex(const uint8_t *b, int n) { /* NULL: not known */
  for (int i = 0; i < n; i++) {
    str_add(text, i ? " " : "");
    if (b) {
      str_add_hex2(text, b[i]);
    } else {
      str_add(text, "??");
    }
  }
  str_add(text, "\n");
  if (strlen(text) > LINE_MAX * 3) {
    flush();
  }
}

bool nfc_file_save(const char *path, const NfcDump *d) {
  static const uint8_t NOTHING[32];
  const NfcCard *c = &d->card;
  if (!storage_open(path, true)) {
    return false;
  }
  failed = false;
  text[0] = '\0';
  str_add(text, "Filetype: Flipper NFC device\nVersion: 4\nDevice type: ");
  str_add(text, d->kind == DumpTag       ? "NTAG/Ultralight"
                : d->kind == DumpClassic ? "Mifare Classic"
                                         : "ISO14443-3A");
  str_add(text, "\nUID: ");
  add_hex(c->uid, c->uid_len);
  str_add(text, "ATQA: ");
  add_hex((const uint8_t[]){c->atqa[1], c->atqa[0]}, 2);
  str_add(text, "SAK: ");
  add_hex(&c->sak, 1);
  if (d->kind == DumpTag) {
    const char *name = dump_name(d);
    str_add(text, "Data format version: 2\nNTAG/Ultralight type: ");
    str_add(text, name[0] == 'U' ? "Mifare " : "");
    str_add(text, name);
    str_add(text, "\nSignature: ");
    add_hex(NOTHING, 32);
    str_add(text, "Mifare version: ");
    add_hex(d->version, 8);
    for (int i = 0; i < 3; i++) {
      str_add(text, "Counter ");
      str_add_int(text, i);
      str_add(text, ": 0\nTearing ");
      str_add_int(text, i);
      str_add(text, ": 00\n");
    }
    str_add(text, "Pages total: ");
    str_add_int(text, d->units);
    str_add(text, "\nPages read: ");
    str_add_int(text, dump_known_count(d));
    str_add(text, "\n");
  } else if (d->kind == DumpClassic) {
    str_add(text, "Mifare Classic type: ");
    str_add(text, d->units == 20 ? "MINI" : d->units == 64 ? "1K" : "4K");
    str_add(text, "\nData format version: 2\n");
  }
  int size = dump_unit_size(d);
  for (int u = 0; u < d->units; u++) {
    str_add(text, d->kind == DumpTag ? "Page " : "Block ");
    str_add_int(text, u);
    str_add(text, ": ");
    add_hex(dump_known(d, u) ? &d->data[u * size] : NULL, size);
  }
  if (d->kind == DumpTag) {
    str_add(text, "Failed authentication attempts: 0\n");
  }
  flush();
  return storage_close() && !failed;
}

static int hex_digit(char c) {
  return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* Returns how many bytes there were; -1 for anything that isn't hex, such as "??". */
static int parse_hex(const char *s, uint8_t *out, int max) {
  int n = 0;
  while (*s) {
    if (*s == ' ') {
      s++;
      continue;
    }
    int hi = hex_digit(s[0]), lo = hi < 0 ? -1 : hex_digit(s[1]);
    if (lo < 0 || n == max) {
      return -1;
    }
    out[n++] = (uint8_t)(hi << 4 | lo);
    s += 2;
  }
  return n;
}

static const char *after(const char *line, const char *start) {
  size_t n = strlen(start);
  return strlen(line) >= n && memcmp(line, start, n) == 0 ? line + n : NULL;
}

typedef struct {
  bool uid, sak, ready, bad;
  int version;
} Progress;

static void take_line(const char *line, NfcDump *d, Progress *p) {
  const char *v;
  uint8_t b[32];
  if ((v = after(line, "Version: "))) {
    p->version = v[0] - '0';
  } else if ((v = after(line, "UID: "))) {
    int n = parse_hex(v, d->card.uid, 10);
    p->uid = n == 4 || n == 7 || n == 10;
    d->card.uid_len = (uint8_t)(p->uid ? n : 0);
  } else if ((v = after(line, "ATQA: "))) {
    if (parse_hex(v, b, 2) == 2) {
      bool low_first = p->version < 3;
      d->card.atqa[0] = b[low_first ? 0 : 1];
      d->card.atqa[1] = b[low_first ? 1 : 0];
    }
  } else if ((v = after(line, "SAK: "))) {
    p->sak = parse_hex(v, &d->card.sak, 1) == 1;
  } else if ((v = after(line, "Mifare version: "))) {
    if (parse_hex(v, b, 8) == 8) {
      memcpy(d->version, b, 8);
    }
  } else if ((v = after(line, "Page ")) || (v = after(line, "Block "))) {
    if (!p->ready) {
      p->ready = p->sak && dump_prepare(d);
      p->bad = !p->ready || p->bad;
    }
    int u = 0, digits = 0;
    for (; *v >= '0' && *v <= '9' && digits < 3; v++, digits++) {
      u = u * 10 + *v - '0';
    }
    bool page = line[0] == 'P';
    if (p->bad || !digits || v[0] != ':' || page != (d->kind == DumpTag)) {
      p->bad = true;
    } else if (parse_hex(v + 1, b, 16) == dump_unit_size(d)) {
      dump_set(d, u, b);
    }
  }
}

bool nfc_file_load(const char *path, NfcDump *d) {
  char line[LINE_MAX + 1], chunk[128];
  int len = 0, got;
  Progress p = {.version = 4};
  memset(d, 0, sizeof *d);
  if (!storage_open(path, false)) {
    return false;
  }
  while ((got = storage_next(chunk, sizeof chunk)) > 0) {
    for (int i = 0; i < got; i++) {
      if (chunk[i] == '\n' || chunk[i] == '\r') {
        line[len] = '\0';
        take_line(line, d, &p);
        len = 0;
      } else if (len < LINE_MAX) {
        line[len++] = chunk[i];
      }
    }
  }
  line[len] = '\0';
  take_line(line, d, &p);
  storage_close();
  return got == 0 && p.uid && !p.bad;
}
