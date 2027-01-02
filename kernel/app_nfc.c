/* NFC: read a card, keep it on the SD card, and write links, text or a saved card to another.
 * What can be read and written, and what is left alone, is decided in kernel/nfc_dump.c. */
#include "apps.h"
#include "log.h"
#include "nfc.h"
#include "nfc_dump.h"
#include "notify.h"
#include "storage.h"
#include "str.h"
#include "systick.h"
#include <stddef.h>
#include <string.h>

#define DIR "BOKOS/NFC"
#define KEY_FILE DIR "/keys.txt"
#define MAX_SAVED 48
#define PATH_MAX (STORAGE_NAME_MAX + 24)
#define STEP_MS 60U /* of card work per frame */

static NfcDump dump; /* the card on screen */
static char saved_name[STORAGE_NAME_MAX + 1]; /* its name on the SD card, "" if not saved */
static int close_count; /* screens to close when leaving it */

static bool file_path(char *out, const char *name) {
  out[0] = '\0';
  str_add(out, DIR "/");
  str_add_n(out, name, STORAGE_NAME_MAX);
  str_add(out, ".nfc");
  return strlen(name) + 4 <= STORAGE_NAME_MAX;
}

static bool make_folder(void) {
  return storage_mkdir("BOKOS") && storage_mkdir(DIR);
}

static void back(void) {
  notify_tune(TUNE_BACK);
  nav_pop();
}

static void add_id(char *out, const NfcCard *c) {
  for (int i = 0; i < c->uid_len; i++) {
    /* Spaces between bytes if they fit, otherwise only after the fourth. */
    str_add(out, i && (c->uid_len == 4 || (c->uid_len == 7 && i == 4)) ? " " : "");
    str_add_hex2(out, c->uid[i]);
  }
}

/* ---- keys: the factory ones, and the user's own from the SD card ---- */

#define MAX_KEYS 32
#define KEY_BYTES 1024
static NfcKey key_list[MAX_KEYS];
static NfcKeys keys = {key_list, 0};
static char key_text[KEY_BYTES + 1];

static bool parse_key(const char *s, uint8_t *out) {
  for (int i = 0; i < 12; i++) {
    char c = s[i];
    int v = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    if (v < 0) {
      return false;
    }
    out[i / 2] = (uint8_t)(out[i / 2] << 4 | v);
  }
  return s[12] == '\0' || s[12] == '\n' || s[12] == '\r' || s[12] == ' ';
}

static void load_keys(void) {
  keys.count = 0;
  for (int i = 0; i < NFC_FACTORY_KEY_COUNT; i++) {
    memcpy(key_list[keys.count++], NFC_FACTORY_KEYS[i], 6);
  }
  int n = storage_read(KEY_FILE, 0, key_text, KEY_BYTES);
  key_text[n > 0 ? n : 0] = '\0';
  for (const char *p = key_text; *p && keys.count < MAX_KEYS;) {
    keys.count += parse_key(p, key_list[keys.count]); /* other lines are notes */
    while (*p && *p != '\n') {
      p++;
    }
    p += *p == '\n';
  }
}

static void key_typed(const char *typed) {
  NfcKey k;
  if (!parse_key(typed, k)) {
    ui_toast("Needs 12 of 0-9, A-F");
    return;
  }
  load_keys();
  for (int i = 0; i < keys.count; i++) {
    if (memcmp(key_list[i], k, 6) == 0) {
      ui_toast("Already on the list");
      return;
    }
  }
  size_t n = strlen(key_text);
  bool full = keys.count >= MAX_KEYS || n + 14 > KEY_BYTES;
  if (!full) {
    str_add(key_text, n && key_text[n - 1] != '\n' ? "\n" : "");
    str_add(key_text, typed);
    str_add(key_text, "\n");
  }
  bool ok = !full && make_folder() && storage_write(KEY_FILE, key_text, (int)strlen(key_text));
  notify_tune(ok ? TUNE_FOUND : TUNE_LOSE);
  ui_toast(ok ? "Key added" : full ? "The key list is full" : "Needs an SD card");
}

/* ---- looking for a card: shared by reading and writing ---- */

static bool chip_failed, lost;
static CardResult seen;
static uint32_t next_look;
static NfcJob job;

static void radio_on(void) {
  load_keys();
  nfc_init();
  chip_failed = true;
  for (int i = 0; i < 3 && chip_failed; i++) {
    nfc_reset();
    chip_failed = !nfc_field_on_iso14443a();
    if (chip_failed) {
      log_line("nfc: chip not ready");
    }
  }
  seen = CardNone;
  lost = false;
  next_look = systick_millis();
}

static void radio_off(void) {
  nfc_reset(); /* field off */
}

static bool look(NfcCard *c) {
  if (chip_failed || (int32_t)(systick_millis() - next_look) < 0) {
    return false;
  }
  seen = nfc_read_card(c);
  next_look = systick_millis() + 250U;
  if (seen != CardFound) {
    return false;
  }
  char s[48] = "nfc: id ";
  for (int i = 0; i < c->uid_len; i++) {
    str_add_hex2(s, c->uid[i]);
  }
  str_add(s, " sak ");
  str_add_hex2(s, c->sak);
  log_line(s);
  notify_haptic(60);
  return true;
}

static void look_draw(const char *prompt) {
  if (chip_failed) {
    text_center(64, 30, "NFC chip not ready", Black);
    return;
  }
  /* Ripples from the back of the device, and a card drifting towards it */
  int f = (int)(ui_frame() % 48U);
  canvas_clip(13, 52);
  for (int i = 0; i < 3; i++) {
    int r = (f / 2 + i * 8) % 24;
    canvas_circle(40, 33, r + 4, Black);
    canvas_circle(40, 33, r + 5, Black);
  }
  canvas_clip(0, CANVAS_H);
  canvas_round_fill(34, 27, 13, 13, 2, Black);
  int cx = 82 + wave(ui_frame() * 4U, 5);
  canvas_round_fill(cx - 1, 24, 30, 20, 2, White);
  canvas_round_frame(cx, 25, 28, 18, 2, Black);
  canvas_round_frame(cx + 1, 26, 26, 16, 1, Black);
  canvas_fill(cx + 4, 30, 6, 4, Black);
  canvas_fill(cx + 4, 38, 14, 1, Black);
  text_center(64, 55, seen == CardSeveral ? "One card at a time" : seen == CardUnstable ? "Hold it still..." : prompt, Black);
}

static void progress_draw(const char *doing) {
  text_center(64, 18, lost ? "Lost the card" : doing, Black);
  ui_bar(8, 30, 112, 11, job.at, job.total);
  text_center(64, 49, lost ? "Put it back to go on" : "Hold it still", Black);
}

/* The last exchanges with the card, for the log when something goes wrong: what was done and how
 * many bytes or bits came back. */
#define TRACE 32
static struct {
  char what;
  int16_t sent, got;
  uint8_t first[3]; /* what a card said on waking */
} trace[TRACE];
static unsigned traced;

static int note_down(char what, int sent, int got) {
  trace[traced % TRACE].what = what;
  trace[traced % TRACE].sent = (int16_t)sent;
  trace[traced++ % TRACE].got = (int16_t)got;
  return got;
}
static int traced_wake(uint8_t *rx, int max) {
  uint8_t *first = trace[traced % TRACE].first;
  int got = note_down('w', 0, NFC_RADIO.wake(rx, max));
  for (int i = 0; i < 3; i++) {
    first[i] = i < got ? rx[i] : 0;
  }
  return got;
}
static int traced_exchange(const uint8_t *tx, int len, bool anticollision, uint8_t *rx, int max) {
  return note_down('x', len, NFC_RADIO.exchange(tx, len, anticollision, rx, max));
}
static int traced_bits(const uint8_t *tx, int tx_bits, uint8_t *rx, int max_bits, uint32_t timeout_us) {
  return note_down('b', tx_bits, NFC_RADIO.bits(tx, tx_bits, rx, max_bits, timeout_us));
}
static const NfcRadio TRACED = {traced_wake, traced_exchange, traced_bits};

static void log_trace(void) {
  char s[64] = "nfc: lost at ";
  str_add_int(s, job.at);
  str_add(s, ", known ");
  str_add_int(s, dump_known_count(job.dump));
  log_line(s);
  s[0] = '\0';
  for (unsigned i = traced > TRACE ? traced - TRACE : 0; i < traced; i++) {
    char w[2] = {trace[i % TRACE].what, '\0'};
    str_add(s, " ");
    str_add(s, w);
    str_add_int(s, trace[i % TRACE].sent);
    str_add(s, ">");
    str_add_int(s, trace[i % TRACE].got);
    for (int k = 0; trace[i % TRACE].what == 'w' && k < trace[i % TRACE].got && k < 3; k++) {
      uint8_t v = trace[i % TRACE].first[k];
      char hex[4] = {k ? '.' : '=', "0123456789ABCDEF"[v >> 4], "0123456789ABCDEF"[v & 15], '\0'};
      str_add(s, hex);
    }
    if (strlen(s) > 44 || i + 1 == traced) {
      log_line(s);
      s[0] = '\0';
    }
  }
}

/* Works on the job for a moment. */
static JobState work(JobState (*step)(NfcJob *, const NfcRadio *, const NfcKeys *)) {
  uint32_t start = systick_millis();
  JobState s;
  do {
    s = step(&job, &TRACED, &keys);
  } while (s == JobWorking && systick_millis() - start < STEP_MS);
  if (s == JobLost && !lost) {
    notify_haptic(120);
    log_trace();
  }
  lost = s == JobLost;
  return s;
}

/* ---- the card on screen ---- */

static void log_counts(const char *what, int good, int all) {
  char s[48] = "nfc: ";
  str_add(s, what);
  str_add(s, " ");
  str_add_int(s, good);
  str_add(s, " of ");
  str_add_int(s, all);
  log_line(s);
}

static bool is_empty(const NfcDump *d) {
  int size = dump_unit_size(d);
  for (int u = 0; u < d->units; u++) {
    /* An empty phone-readable message still has a few bytes at the start. */
    bool start = d->kind == DumpTag ? u < 6 : u < 5;
    for (int i = 0; i < size && !start && nfc_can_write(d, u); i++) {
      if (!dump_known(d, u) || d->data[u * size + i]) {
        return false;
      }
    }
  }
  return true;
}

static char content[NDEF_TEXT_MAX + 32];
static int content_kind; /* 0 nothing found, 1 text, 2 link */

static void card_enter(void) {
  bool link = false;
  content_kind = nfc_find_text(&dump, content, &link) ? link ? 2 : 1 : 0;
}

static void card_draw(void) {
  char s[40] = "";
  ui_header(saved_name[0] ? saved_name : dump_name(&dump), saved_name[0] ? "saved" : NULL);
  add_id(s, &dump.card);
  text_center(64, 13, s, Black);
  if (dump.kind == DumpNone) {
    text_center(64, 27, iso14443a_random_id(&dump.card) ? "New ID every time" : "Only shows its ID", Black);
    ui_hint(NULL, NULL, saved_name[0] ? NULL : "Save");
    return;
  }
  canvas_fill(4, 23, 120, 1, Black);
  if (content_kind) {
    /* Two lines, cut where the first one is full */
    char first[NDEF_TEXT_MAX + 32];
    int n = 0;
    do {
      first[n] = content[n];
      first[n + 1] = '\0';
      n++;
    } while (content[n] && text_bold_width(first) < 112);
    bool two = content[n] != '\0';
    text_bold(4, two ? 26 : 31, first, Black);
    text_fit(4, 36, two ? &content[n] : "", 120, Black);
  } else {
    text_center(64, 27, is_empty(&dump) ? "Nothing written on it" : "Has data, but no text", Black);
    int known = dump_known_count(&dump);
    s[0] = '\0';
    str_add_int(s, known == dump.units ? known : dump.units - known);
    str_add(s, dump.kind == DumpTag ? " pages" : " blocks");
    str_add(s, known == dump.units ? " read" : " locked");
    text_center(64, 39, s, Black);
  }
  ui_hint("Bytes", "Write", saved_name[0] ? NULL : "Save");
}

static void card_leave(void) {
  int n = close_count;
  close_count = 1;
  notify_tune(TUNE_BACK);
  while (n-- > 0) {
    nav_pop();
  }
}

static bool file_exists(const char *name) {
  char path[PATH_MAX];
  uint32_t size;
  return file_path(path, name) && storage_size(path, &size);
}

static void save_as(const char *name) {
  char path[PATH_MAX], unique[KEYBOARD_MAX + 8] = "";
  str_add_n(unique, name, KEYBOARD_MAX);
  for (int n = 2; n < 100 && file_exists(unique); n++) { /* never overwrite one */
    unique[0] = '\0';
    str_add_n(unique, name, KEYBOARD_MAX);
    str_add(unique, " ");
    str_add_int(unique, n);
  }
  bool ok = make_folder() && file_path(path, unique) && nfc_file_save(path, &dump);
  notify_tune(ok ? TUNE_FOUND : TUNE_LOSE);
  ui_toast(ok ? "Saved" : "Needs an SD card");
  if (ok) {
    saved_name[0] = '\0';
    str_add(saved_name, unique);
  }
}

/* ---- every byte ---- */

#define BYTE_ROWS 5
static int top_row;

static void bytes_enter(void) {
  top_row = 0;
}

static void bytes_draw(void) {
  int size = dump_unit_size(&dump), per_unit = size / 4, rows = dump.units * per_unit;
  char s[24] = "";
  str_add(s, size == 4 ? "Page " : "Block ");
  str_add_int(s, top_row / per_unit);
  char of[12] = "of ";
  str_add_int(of, dump.units - 1);
  ui_header(s, of);
  for (int r = 0; r < BYTE_ROWS && top_row + r < rows; r++) {
    int at = (top_row + r) * 4, y = 13 + r * 10;
    bool known = dump_known(&dump, at / size);
    if (at % size == 0) { /* where a page or block starts */
      canvas_fill(0, y + 1, 2, size == 4 ? 6 : 8, Black);
    }
    for (int i = 0; i < 4; i++) {
      char h[3] = "";
      if (known) {
        str_add_hex2(h, dump.data[at + i]);
      }
      text_bold(6 + i * 18, y, known ? h : "??", Black);
      uint8_t b = dump.data[at + i];
      char c[2] = {(char)(known && b > ' ' && b < 127 ? b : '.'), '\0'};
      text_bold(84 + i * 9, y, c, Black);
    }
  }
  ui_scrollbar(13, 50, top_row, rows - BYTE_ROWS + 1);
}

static void bytes_event(const InputEvent *e) {
  int per_unit = dump_unit_size(&dump) / 4, max = dump.units * per_unit - BYTE_ROWS;
  int jump = per_unit == 4 ? 4 : BYTE_ROWS;
  int d = ui_step(e, ButtonDown) ? 1 : ui_step(e, ButtonUp) ? -1 : ui_step(e, ButtonRight) ? jump : ui_step(e, ButtonLeft) ? -jump : 0;
  if (d) {
    top_row = top_row + d < 0 ? 0 : top_row + d > max ? max : top_row + d;
  } else if (ui_tap(e, ButtonBack)) {
    back();
  }
}

static const Screen BYTES_SCREEN = {bytes_enter, NULL, bytes_draw, bytes_event, false};

/* ---- writing ---- */

typedef enum { FromCard, FromLink, FromText, FromNothing } Source;
typedef enum { Looking, Asking, Writing, Finished } WriteStage;
static Source source;
static WriteStage stage;
static bool composed;
static char typed[KEYBOARD_TEXT_MAX + 1];
static NfcCard onto;
static NfcDump made; /* what to write, laid out for the card it goes on */
static const char *verdict, *note;
static bool went_well;

static void write_enter(void) {
  stage = Looking;
  radio_on();
}

static void finish(bool ok, const char *what, const char *more) {
  stage = Finished;
  went_well = ok;
  verdict = what;
  note = more;
  notify_tune(ok ? TUNE_FOUND : TUNE_LOSE);
  notify_haptic(ok ? 60 : 200);
  ui_led(ok ? 0 : 120, ok ? 120 : 0, 0, 800);
  log_line(what);
}

static void write_work(void) {
  if (!composed) {
    made.card = onto;
    if (!nfc_identify(&NFC_RADIO, &made)) {
      if (onto.sak != 0x00) {
        finish(false, "Can't write to this", "It only shows its ID");
      }
      lost = true;
      return;
    }
    if (source == FromCard && (made.kind != dump.kind || made.units != dump.units)) {
      finish(false, "Not the same kind", dump_name(&made));
      return;
    }
    if (source != FromCard && !nfc_compose(&made, source == FromNothing ? NULL : typed, source == FromLink)) {
      finish(false, "Too long for this card", dump_name(&made));
      return;
    }
    composed = true;
    nfc_write_begin(&job, source == FromCard ? &dump : &made, &onto);
  }
  JobState s = work(nfc_write_step);
  if (s == JobRefused) {
    finish(false, "Can't write to this", dump_name(&made));
  } else if (s == JobDone) {
    log_counts("not written", job.missed, job.dump->units);
    if (job.missed) {
      finish(false, "Not all of it", "Parts of it are locked");
    } else {
      finish(true, source == FromNothing ? "Erased and checked" : "Written and checked",
             source == FromLink || source == FromText
                 ? made.kind == DumpTag ? "Hold a phone to it" : "Phones can't read this kind"
                 : NULL);
    }
  }
}

static void write_draw(void) {
  static const char *const TITLE[] = {"Write a copy", "Write a link", "Write text", "Erase"};
  ui_header(TITLE[source], NULL);
  if (stage == Looking) {
    if (look(&onto)) {
      stage = Asking;
    }
    look_draw("Hold card to back");
  } else if (stage == Asking) {
    char id[32] = "";
    add_id(id, &onto);
    text_center(64, 15, iso14443a_describe(&onto), Black);
    text_center(64, 26, id, Black);
    text_center(64, 39, source == FromNothing ? "Erase all of it?" : "Write over it?", Black);
    ui_hint("Back", source == FromNothing ? "Erase" : "Write", NULL);
  } else if (stage == Writing) {
    write_work();
    progress_draw(source == FromNothing ? "Erasing" : "Writing");
  } else {
    if (went_well) { /* a big tick */
      for (int i = 0; i < 4; i++) {
        canvas_line(54, 20 + i, 61, 27 + i, Black);
        canvas_line(61, 27 + i, 75, 13 + i, Black);
      }
    } else {
      for (int i = 0; i < 4; i++) {
        canvas_line(56 + i, 14, 68 + i, 28, Black);
        canvas_line(68 + i, 14, 56 + i, 28, Black);
      }
    }
    text_center(64, 34, verdict, Black);
    if (note) {
      text_center(64, 44, note, Black);
    }
    ui_hint(NULL, "Done", NULL);
  }
}

static void write_event(const InputEvent *e) {
  if (ui_tap(e, ButtonBack) || (stage == Asking && ui_tap(e, ButtonLeft)) || (stage == Finished && ui_tap(e, ButtonOk))) {
    back();
  } else if (stage == Asking && ui_tap(e, ButtonOk)) {
    stage = Writing;
    composed = false;
    lost = false;
    job = (NfcJob){.total = 1};
  }
}

static const Screen WRITE_SCREEN = {write_enter, radio_off, write_draw, write_event, true};

static void write_from(Source s) {
  source = s;
  nav_push(&WRITE_SCREEN);
}

static void text_typed(const char *t) {
  typed[0] = '\0';
  str_add_n(typed, t, KEYBOARD_TEXT_MAX);
  nav_push(&WRITE_SCREEN);
}

static void card_event(const InputEvent *e) {
  if (ui_tap(e, ButtonBack)) {
    card_leave();
  } else if (ui_tap(e, ButtonRight) && !saved_name[0]) {
    char name[16] = "Card ";
    str_add_hex2(name, dump.card.uid[dump.card.uid_len - 2]);
    str_add_hex2(name, dump.card.uid[dump.card.uid_len - 1]);
    keyboard_open("Name this card", name, save_as);
  } else if (dump.kind != DumpNone && ui_tap(e, ButtonLeft)) {
    nav_push(&BYTES_SCREEN);
  } else if (dump.kind != DumpNone && ui_tap(e, ButtonOk)) {
    write_from(FromCard);
  }
}

static const Screen CARD_SCREEN = {card_enter, NULL, card_draw, card_event, false};

/* ---- reading ---- */

static bool reading;

static void read_enter(void) {
  reading = false;
  radio_on();
}

static void read_draw(void) {
  ui_header("Read a card", NULL);
  if (!reading) {
    NfcCard c;
    if (look(&c)) {
      memset(&dump, 0, sizeof dump);
      dump.card = c;
      nfc_read_begin(&job, &dump);
      reading = true;
      ui_led(0, 120, 0, 600);
    }
    look_draw("Hold card to back");
    return;
  }
  JobState s = work(nfc_read_step);
  progress_draw("Reading");
  if (s == JobDone || s == JobRefused) {
    if (s == JobDone) {
      log_counts(dump_name(&dump), dump_known_count(&dump), dump.units);
    }
    notify_tune(TUNE_FOUND);
    notify_haptic(40);
    saved_name[0] = '\0';
    close_count = 2; /* and this one, or it would read the same card again */
    nav_push(&CARD_SCREEN);
  }
}

static void read_event(const InputEvent *e) {
  if (ui_tap(e, ButtonBack)) {
    back();
  }
}

static const Screen READ_SCREEN = {read_enter, radio_off, read_draw, read_event, true};

/* ---- saved cards ---- */

static StorageEntry saved[MAX_SAVED];
static int saved_count;
static List saved_list, edit_list;
static bool sure;

static void load_saved(void) {
  int n = storage_list(DIR, saved, MAX_SAVED);
  saved_count = 0;
  for (int i = 0; i < n; i++) {
    size_t len = strlen(saved[i].name);
    if (!saved[i].is_dir && !saved[i].truncated && len > 4 && str_order(&saved[i].name[len - 4], ".nfc") == 0) {
      StorageEntry e = saved[i];
      e.name[len - 4] = '\0';
      int at = saved_count++;
      for (; at > 0 && str_order(saved[at - 1].name, e.name) > 0; at--) {
        saved[at] = saved[at - 1];
      }
      saved[at] = e;
    }
  }
  list_resize(&saved_list, saved_count);
}

static const char *chosen(void) {
  return saved[saved_list.selected].name;
}

static void renamed(const char *name) {
  char from[PATH_MAX], to[PATH_MAX];
  ui_toast(file_path(from, chosen()) && file_path(to, name) && storage_rename(from, to) ? "Renamed" : "That didn't work");
  nav_pop();
}

static void edit_row(int i, int y, bool selected) {
  (void)selected;
  text_bold(5, y + 2, i == 0 ? "Rename" : sure ? "Delete: press again" : "Delete", Black);
}

static void edit_draw(void) {
  ui_header(chosen(), NULL);
  list_draw(&edit_list, 12, 13, 4, edit_row);
}

static void edit_event(const InputEvent *e) {
  if (list_event(&edit_list, e)) {
    sure = false;
  } else if (ui_tap(e, ButtonBack)) {
    back();
  } else if (ui_tap(e, ButtonOk)) {
    char path[PATH_MAX];
    if (edit_list.selected == 0) {
      keyboard_open("New name", chosen(), renamed);
    } else if (!sure) {
      sure = true;
      notify_haptic(30);
    } else {
      ui_toast(file_path(path, chosen()) && storage_delete(path) ? "Deleted" : "That didn't work");
      nav_pop();
    }
  }
}

static const Screen EDIT_SCREEN = {NULL, NULL, edit_draw, edit_event, false};

static void saved_row(int i, int y, bool selected) {
  (void)selected;
  text_fit(5, y + 2, saved[i].name, 112, Black);
}

static void saved_draw(void) {
  ui_header("Saved cards", saved_count ? "hold: edit" : NULL);
  if (saved_count == 0) {
    text_center(64, 26, "None yet", Black);
    text_center(64, 39, "Read one, then Save", Black);
    return;
  }
  list_draw(&saved_list, 12, 13, 4, saved_row);
}

static void saved_event(const InputEvent *e) {
  if (ui_tap(e, ButtonBack)) {
    back();
  } else if (saved_count == 0 || list_event(&saved_list, e)) {
    return;
  } else if (ui_tap(e, ButtonOk)) {
    char path[PATH_MAX];
    if (file_path(path, chosen()) && nfc_file_load(path, &dump)) {
      saved_name[0] = '\0';
      str_add(saved_name, chosen());
      close_count = 1;
      nav_push(&CARD_SCREEN);
    } else {
      ui_toast("Can't read that file");
    }
  } else if (e->button == ButtonOk && e->type == InputLong) {
    notify_haptic(30);
    sure = false;
    list_reset(&edit_list, 2);
    nav_push(&EDIT_SCREEN);
  }
}

static const Screen SAVED_SCREEN = {load_saved, NULL, saved_draw, saved_event, false};

/* ---- the menu ---- */

static List menu;
enum { Read, Saved, Link, Text, Erase, Key, MENU_ROWS };

static void menu_enter(void) {
  list_resize(&menu, MENU_ROWS);
}

static void menu_row(int i, int y, bool selected) {
  (void)selected;
  static const char *const NAME[] = {"Read a card", "Saved cards", "Write a link", "Write text", "Erase a card", "Add a key"};
  text_bold(5, y + 2, NAME[i], Black);
}

static void menu_draw(void) {
  ui_header("NFC", NULL);
  list_draw(&menu, 12, 13, 4, menu_row);
}

static void menu_event(const InputEvent *e) {
  if (list_event(&menu, e)) {
    return;
  }
  if (ui_tap(e, ButtonBack)) {
    back();
  } else if (ui_tap(e, ButtonOk)) {
    switch (menu.selected) {
    case Read:
      nav_push(&READ_SCREEN);
      break;
    case Saved:
      list_reset(&saved_list, 0);
      nav_push(&SAVED_SCREEN);
      break;
    case Link:
      source = FromLink;
      keyboard_open_text("Link, like bok-os.com", "", text_typed);
      break;
    case Text:
      source = FromText;
      keyboard_open_text("Type your text", "", text_typed);
      break;
    case Erase:
      write_from(FromNothing);
      break;
    default:
      keyboard_open("Key: 12 of 0-9, A-F", "", key_typed);
    }
  }
}

const Screen NFC_SCREEN = {menu_enter, NULL, menu_draw, menu_event, false};
