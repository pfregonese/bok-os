#pragma once

#include <stdbool.h>

#define FONT_WIDTH 5
#define FONT_HEIGHT 7

/* Draws text with its top-left at (x, y). scale=1 is native size (5x7 px/char), scale=2
 * doubles every pixel, etc. Characters not in the table (see kernel/font.c -- the full
 * A-Z/0-9 set plus the punctuation a menu system needs) draw as blank space but still
 * advance the cursor, so unknown characters don't corrupt layout, they just go quiet. */
void font_draw_text(int x, int y, const char *text, int scale);

/* Same as font_draw_text(), but draws each glyph's "on" pixels using `ink` instead of
 * always `true` -- pass `false` to draw light-on-dark text over a background a caller
 * has already filled solid (the GUI's selected-menu-row look). font_draw_text() is just
 * font_draw_text_ex(..., true). */
void font_draw_text_ex(int x, int y, const char *text, int scale, bool ink);

/* Pixel width of `text` at the given scale -- for centering before drawing. */
int font_text_width(const char *text, int scale);
