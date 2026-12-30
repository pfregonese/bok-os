#pragma once

#include "icons.h"
#include <stdbool.h>

/*
 * Bok OS's menu widget -- a scrollable icon+label list with a title bar, built directly
 * on display.c/font.c (no retained-mode widget tree, no allocation -- a Menu is just a
 * view over a caller-owned MenuItem array, redrawn fresh every frame like everything
 * else in this project so far).
 */

typedef struct {
  const char *label;
  const Icon *icon; /* may be NULL -- row draws with no icon, label shifts left */
} MenuItem;

typedef struct {
  const char *title;
  const MenuItem *items;
  int count;
  int selected;
  int scroll_offset; /* index of the first visible row -- menu_draw() keeps this in
                         sync with `selected` each call, callers never set it directly */
} Menu;

void menu_init(Menu *menu, const char *title, const MenuItem *items, int count);

/* delta: +1/-1 (Down/Up). Clamps at the ends -- doesn't wrap, so a long list doesn't
 * leave the user wondering if they've seen everything or it looped. */
void menu_move(Menu *menu, int delta);

/* Clears the display, draws the title bar + visible rows (auto-scrolling so `selected`
 * is always on-screen) + a scrollbar thumb if the list doesn't fit, and flushes. */
void menu_draw(Menu *menu);
