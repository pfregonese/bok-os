#pragma once
#include "battery.h"
#include "canvas.h"
#include "input.h"

/* ---- screens: each draws a full frame into the canvas; ui.c handles the rest ---- */
typedef struct {
  void (*enter)(void); /* pushed, or uncovered again; may be NULL */
  void (*leave)(void); /* popped, or covered; may be NULL */
  void (*draw)(void);
  void (*event)(const InputEvent *e);
  bool keep_awake; /* no auto-off while this screen is open */
} Screen;

void nav_push(const Screen *s);
void nav_pop(void);
/* Back to the home screen from any depth. */
void nav_home(void);
/* One frame: input, drawing, transition, backlight, LED. */
void nav_frame(void);

/* Covers whatever is open with the lock screen, until ui_unlock(). */
void ui_lock(void);
void ui_unlock(void);
bool ui_locked(void);
/* A button press that came over USB. */
void ui_press(Button b, bool hold);

/* ---- feedback ---- */
void ui_toast(const char *text);
void ui_led(uint8_t r, uint8_t g, uint8_t b, uint32_t ms);
/* Drop everything to full brightness while on (flashlight). */
void ui_force_bright(bool on);
/* Cached; refreshed every few seconds. */
const BatteryInfo *ui_battery(void);
uint32_t ui_frame(void); /* increments every frame: the animation clock */

/* ---- widgets ---- */
void ui_header(const char *title, const char *right);
/* Hint bar along the bottom, e.g. ui_hint("Exit", "Save", "Send"); NULL to skip one. */
void ui_hint(const char *left, const char *center, const char *right);
void ui_bar(int x, int y, int w, int h, int value, int max);
void ui_scrollbar(int y, int h, int index, int count);

typedef struct {
  int count, selected;
  int scroll_q8, cursor_q8; /* animated positions, in rows */
} List;

void list_reset(List *l, int count);
/* Keeps the selection where it was, if it still exists. */
void list_resize(List *l, int count);
/* True if the event moved the selection (Up/Down, with wrap-around and hold-to-repeat). */
bool list_event(List *l, const InputEvent *e);
/* Rows are drawn black on white; the highlight glides and inverts what is under it. */
void list_draw(List *l, int y, int row_h, int rows, void (*row)(int index, int y, bool selected));

/* True for a tap, or for hold-to-repeat. */
bool ui_step(const InputEvent *e, Button b);
bool ui_tap(const InputEvent *e, Button b);

/* kernel/keyboard.c: asks for a short name that is safe to use as a file name. Calls `done`
 * with it after closing; cancelling just closes. */
#define KEYBOARD_MAX 20
void keyboard_open(const char *title, const char *initial, void (*done)(const char *text));
/* The same for longer text, with every symbol. */
#define KEYBOARD_TEXT_MAX 80
void keyboard_open_text(const char *title, const char *initial, void (*done)(const char *text));
