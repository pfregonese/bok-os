#pragma once

#define FONT_WIDTH 5
#define FONT_HEIGHT 7

/* Draws text with its top-left at (x, y). scale=1 is native size (5x7 px/char), scale=2
 * doubles every pixel, etc. Characters not in the table (see kernel/font.c -- currently
 * just enough for "BOK OS" and "HELLO WORLD") draw as blank space but still advance the
 * cursor, so unknown characters don't corrupt layout, they just go quiet. */
void font_draw_text(int x, int y, const char *text, int scale);

/* Pixel width of `text` at the given scale -- for centering before drawing. */
int font_text_width(const char *text, int scale);
