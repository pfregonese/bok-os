/* On-screen keyboard: arrows move, OK types, Back deletes (or cancels when empty). */
#include "notify.h"
#include "str.h"
#include "ui.h"
#include <stddef.h>
#include <string.h>

#define COLS 10
#define ROWS 5 /* four of letters, one of wide keys */
#define KEY_W 12
#define KEY_H 10
#define TOP 13

static const char KEYS[ROWS - 1][COLS + 1] = {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm.&+"};
static const char SYMBOLS[ROWS - 1][COLS + 1] = {"1234567890", "/:.-_?=&#%", "@!,;'\"()+*", "$~[]{}<>|\\"};
typedef enum { Shift, Space, Delete, Save, WIDE_KEYS } WideKey;
static const char *const WIDE[WIDE_KEYS] = {"Aa", "Space", "Del", "Save"};
static const unsigned char WIDE_X[WIDE_KEYS + 1] = {0, 21, 58, 86, 121};

static const char *title;
static void (*done)(const char *);
static char text[KEYBOARD_TEXT_MAX + 1];
static int col, line, longest;
static bool shift;
static bool free_text; /* not a file name: anything goes */
static bool symbols;

static WideKey wide_at(int c) { /* which wide key sits under this column */
  int x = c * KEY_W + KEY_W / 2;
  int k = 0;
  while (k < WIDE_KEYS - 1 && x >= WIDE_X[k + 1]) {
    k++;
  }
  return (WideKey)k;
}

static char key_at(int r, int c) {
  char k = symbols ? SYMBOLS[r][c] : KEYS[r][c];
  return shift && k >= 'a' && k <= 'z' ? (char)(k - 32) : k;
}

static const char *wide_label(int k) {
  return k == Shift && symbols ? "ab" : k == Shift && free_text && shift ? "#?" : WIDE[k];
}

static void keyboard_draw(void) {
  int n = (int)strlen(text);
  const char *shown = n ? text : title;
  while (text_width(shown) > 106) { /* the end is where the typing happens */
    shown++;
  }
  text_draw(2, 1, shown, Black);
  if (n && ui_frame() / 16U % 2U == 0) {
    canvas_fill(3 + text_width(shown), 1, 2, 8, Black);
  }
  char left[8] = "";
  str_add_int(left, longest - n);
  text_right(126, 1, left, Black);
  canvas_fill(0, 10, CANVAS_W, 1, Black);
  for (int r = 0; r < ROWS - 1; r++) {
    for (int c = 0; c < COLS; c++) {
      char s[2] = {key_at(r, c), '\0'};
      bool on = r == line && c == col;
      int x = 3 + c * KEY_W, y = TOP + r * KEY_H;
      if (on) {
        canvas_round_fill(x, y, KEY_W, KEY_H + 1, 2, Black);
      }
      text_bold(x + (KEY_W - text_bold_width(s)) / 2, y + 2, s, on ? White : Black);
    }
  }
  int y = TOP + (ROWS - 1) * KEY_H;
  for (int k = 0; k < WIDE_KEYS; k++) {
    bool on = (line == ROWS - 1 && wide_at(col) == (WideKey)k) || (k == Shift && shift && ui_frame() % 2U);
    int x = 3 + WIDE_X[k], w = WIDE_X[k + 1] - WIDE_X[k] - 1;
    if (on) {
      canvas_round_fill(x, y, w, 11, 2, Black);
    }
    text_bold(x + (w - text_bold_width(wide_label(k))) / 2, y + 2, wide_label(k), on ? White : Black);
  }
}

static void erase(void) {
  int n = (int)strlen(text);
  if (n) {
    text[n - 1] = '\0';
  }
  shift = n <= 1 && !free_text;
}

static void finish(void) {
  /* FAT ignores spaces and dots at the end of a name, and hides names starting with a dot. */
  int n = (int)strlen(text), skip = 0;
  while (n && (text[n - 1] == ' ' || (text[n - 1] == '.' && !free_text))) {
    text[--n] = '\0';
  }
  while (text[skip] == ' ' || (text[skip] == '.' && !free_text)) {
    skip++;
  }
  if (skip >= n) {
    ui_toast(free_text ? "Type something first" : "Type a name first");
    return;
  }
  nav_pop();
  done(text + skip);
}

static void type(void) {
  int n = (int)strlen(text);
  char c = ' ';
  bool was_symbols = symbols;
  if (line == ROWS - 1) {
    switch (wide_at(col)) {
    case Shift:
      if (free_text) { /* small letters, capitals, symbols */
        symbols = shift;
        shift = !shift && !was_symbols;
      } else {
        shift = !shift;
      }
      return;
    case Delete:
      erase();
      return;
    case Save:
      finish();
      return;
    default:
      break;
    }
  } else {
    c = key_at(line, col);
  }
  if (n == longest) {
    ui_toast("That's the longest");
    return;
  }
  text[n] = c;
  text[n + 1] = '\0';
  shift = false;
}

static void keyboard_event(const InputEvent *e) {
  int dx = ui_step(e, ButtonRight) ? 1 : ui_step(e, ButtonLeft) ? -1 : 0;
  int dy = ui_step(e, ButtonDown) ? 1 : ui_step(e, ButtonUp) ? -1 : 0;
  if (dx && line == ROWS - 1) { /* jump to the next wide key, not the next column */
    int k = ((int)wide_at(col) + dx + WIDE_KEYS) % WIDE_KEYS;
    col = 0;
    while (wide_at(col) != (WideKey)k) {
      col++;
    }
  } else {
    col = (col + dx + COLS) % COLS;
  }
  line = (line + dy + ROWS) % ROWS;
  if (dx || dy) {
    notify_haptic(6);
  } else if (ui_step(e, ButtonOk) && e->type == InputPress) {
    notify_haptic(12);
    type();
  } else if (ui_tap(e, ButtonBack)) {
    if (text[0]) {
      erase();
    } else {
      nav_pop();
    }
  }
}

static const Screen KEYBOARD_SCREEN = {NULL, NULL, keyboard_draw, keyboard_event, false};

static void open(const char *heading, const char *initial, void (*callback)(const char *)) {
  title = heading;
  done = callback;
  text[0] = '\0';
  str_add_n(text, initial, longest);
  col = 0;
  line = 1;
  symbols = false;
  shift = text[0] == '\0' && !free_text;
  nav_push(&KEYBOARD_SCREEN);
}

void keyboard_open(const char *heading, const char *initial, void (*callback)(const char *)) {
  free_text = false;
  longest = KEYBOARD_MAX;
  open(heading, initial, callback);
}

void keyboard_open_text(const char *heading, const char *initial, void (*callback)(const char *)) {
  free_text = true;
  longest = KEYBOARD_TEXT_MAX;
  open(heading, initial, callback);
}
