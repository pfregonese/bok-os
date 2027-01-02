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
typedef enum { Shift, Space, Delete, Save, WIDE_KEYS } WideKey;
static const char *const WIDE[WIDE_KEYS] = {"Aa", "Space", "Del", "Save"};
static const unsigned char WIDE_X[WIDE_KEYS + 1] = {0, 21, 58, 86, 121};

static const char *title;
static void (*done)(const char *);
static char text[KEYBOARD_MAX + 1];
static int col, line;
static bool shift;

static WideKey wide_at(int c) { /* which wide key sits under this column */
  int x = c * KEY_W + KEY_W / 2;
  int k = 0;
  while (k < WIDE_KEYS - 1 && x >= WIDE_X[k + 1]) {
    k++;
  }
  return (WideKey)k;
}

static char cased(char c) {
  return shift && c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
}

static void keyboard_draw(void) {
  int n = (int)strlen(text);
  text_draw(2, 1, n ? text : title, Black);
  if (n && ui_frame() / 16U % 2U == 0) {
    canvas_fill(3 + text_width(text), 1, 2, 8, Black);
  }
  char left[8] = "";
  str_add_int(left, KEYBOARD_MAX - n);
  text_right(126, 1, left, Black);
  canvas_fill(0, 10, CANVAS_W, 1, Black);
  for (int r = 0; r < ROWS - 1; r++) {
    for (int c = 0; c < COLS; c++) {
      char s[2] = {cased(KEYS[r][c]), '\0'};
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
    text_bold(x + (w - text_bold_width(WIDE[k])) / 2, y + 2, WIDE[k], on ? White : Black);
  }
}

static void erase(void) {
  int n = (int)strlen(text);
  if (n) {
    text[n - 1] = '\0';
  }
  shift = n <= 1;
}

static void finish(void) {
  /* FAT ignores spaces and dots at the end of a name, and hides names starting with a dot. */
  int n = (int)strlen(text), skip = 0;
  while (n && (text[n - 1] == ' ' || text[n - 1] == '.')) {
    text[--n] = '\0';
  }
  while (text[skip] == ' ' || text[skip] == '.') {
    skip++;
  }
  if (skip >= n) {
    ui_toast("Type a name first");
    return;
  }
  nav_pop();
  done(text + skip);
}

static void type(void) {
  int n = (int)strlen(text);
  char c = ' ';
  if (line == ROWS - 1) {
    switch (wide_at(col)) {
    case Shift:
      shift = !shift;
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
    c = cased(KEYS[line][col]);
  }
  if (n == KEYBOARD_MAX) {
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

void keyboard_open(const char *heading, const char *initial, void (*callback)(const char *)) {
  title = heading;
  done = callback;
  text[0] = '\0';
  str_add_n(text, initial, KEYBOARD_MAX);
  col = 0;
  line = 1;
  shift = text[0] == '\0';
  nav_push(&KEYBOARD_SCREEN);
}
