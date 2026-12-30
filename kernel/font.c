/*
 * Original 5x7 bitmap font -- hand-designed, not copied from any existing font table.
 * Each glyph is 7 bytes, one per row, read top-to-bottom; within a byte, bit4 is the
 * leftmost column and bit0 the rightmost, so a row literally reads left-to-right as
 * written. Deliberately small right now: the letters for "BOK OS" / "HELLO WORLD"
 * (B D E H K L O R S W), digits 0-9 for the Milestone 3 scheduler demo's live counter,
 * A C F I N T V Y for Milestone 4's SD test status messages, and M P for its FatFs
 * mount/open messages -- more glyphs get added here as Bok OS actually needs to render
 * more text, rather than front-loading a full alphabet nothing uses yet.
 *
 * Every glyph was drawn as a 7-row x 5-column grid first (# = on, . = off) and the hex
 * below is a direct transcription of that grid, not computed indirectly -- e.g. 'B' row 0
 * is "####." -> 11110 -> 0x1E. Cross-check any glyph that looks wrong on screen against
 * its grid comment before suspecting the rendering code.
 *
 * '-' added for Milestone 5's RSSI readout (dBm values are virtually always negative).
 */

#include "font.h"
#include "display.h"
#include <stddef.h>

typedef struct {
  char c;
  unsigned char rows[FONT_HEIGHT];
} Glyph;

static const Glyph GLYPHS[] = {
    {' ', {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
    /* -: .....  .....  .....  #####  .....  .....  ..... */
    {'-', {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}},
    /* B: ####.  #...#  #...#  ####.  #...#  #...#  ####. */
    {'B', {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}},
    /* D: ####.  #...#  #...#  #...#  #...#  #...#  ####. */
    {'D', {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E}},
    /* E: #####  #....  #....  ####.  #....  #....  ##### */
    {'E', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}},
    /* H: #...#  #...#  #...#  #####  #...#  #...#  #...# */
    {'H', {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
    /* K: #...#  #..#.  #.#..  ##...  #.#..  #..#.  #...# */
    {'K', {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}},
    /* L: #....  #....  #....  #....  #....  #....  ##### */
    {'L', {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}},
    /* O: .###.  #...#  #...#  #...#  #...#  #...#  .###. */
    {'O', {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}},
    /* R: ####.  #...#  #...#  ####.  #.#..  #..#.  #...# */
    {'R', {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}},
    /* S: .####  #....  #....  .###.  ....#  ....#  ####. */
    {'S', {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}},
    /* W: #...#  #...#  #...#  #.#.#  ##.##  #...#  #...# */
    {'W', {0x11, 0x11, 0x11, 0x15, 0x1B, 0x11, 0x11}},
    /* 0: .###.  #...#  #...#  #...#  #...#  #...#  .###. */
    {'0', {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}},
    /* 1: ..#..  .##..  ..#..  ..#..  ..#..  ..#..  .###. */
    {'1', {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    /* 2: .###.  #...#  ....#  ...#.  ..#..  .#...  ##### */
    {'2', {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}},
    /* 3: .###.  #...#  ....#  ..##.  ....#  #...#  .###. */
    {'3', {0x0E, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0E}},
    /* 4: ...#.  ..##.  .#.#.  #..#.  #####  ...#.  ...#. */
    {'4', {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}},
    /* 5: #####  #....  #....  ####.  ....#  #...#  .###. */
    {'5', {0x1F, 0x10, 0x10, 0x1E, 0x01, 0x11, 0x0E}},
    /* 6: ..##.  .#...  #....  ####.  #...#  #...#  .###. */
    {'6', {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}},
    /* 7: #####  ....#  ...#.  ..#..  .#...  .#...  .#... */
    {'7', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}},
    /* 8: .###.  #...#  #...#  .###.  #...#  #...#  .###. */
    {'8', {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}},
    /* 9: .###.  #...#  #...#  .####  ....#  ...#.  .##.. */
    {'9', {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}},
    /* A: ..#..  .#.#.  #...#  #####  #...#  #...#  #...# */
    {'A', {0x04, 0x0A, 0x11, 0x1F, 0x11, 0x11, 0x11}},
    /* C: .####  #....  #....  #....  #....  #....  .#### */
    {'C', {0x0F, 0x10, 0x10, 0x10, 0x10, 0x10, 0x0F}},
    /* F: #####  #....  #....  ####.  #....  #....  #.... */
    {'F', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}},
    /* I: #####  ..#..  ..#..  ..#..  ..#..  ..#..  ##### */
    {'I', {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x1F}},
    /* N: #...#  ##..#  #.#.#  #.#.#  #..##  #...#  #...# */
    {'N', {0x11, 0x19, 0x15, 0x15, 0x13, 0x11, 0x11}},
    /* T: #####  ..#..  ..#..  ..#..  ..#..  ..#..  ..#.. */
    {'T', {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}},
    /* V: #...#  #...#  #...#  #...#  #...#  .#.#.  ..#.. */
    {'V', {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}},
    /* Y: #...#  #...#  .#.#.  ..#..  ..#..  ..#..  ..#.. */
    {'Y', {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}},
    /* M: #...#  ##.##  #.#.#  #...#  #...#  #...#  #...# */
    {'M', {0x11, 0x1B, 0x15, 0x11, 0x11, 0x11, 0x11}},
    /* P: ####.  #...#  #...#  ####.  #....  #....  #.... */
    {'P', {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}},
    /* G: .###.  #....  #....  #.##.  #...#  #...#  .###. */
    {'G', {0x0E, 0x10, 0x10, 0x16, 0x11, 0x11, 0x0E}},
    /* Q: .###.  #...#  #...#  #...#  #.#..  #..#.  .##.# */
    {'Q', {0x0E, 0x11, 0x11, 0x11, 0x14, 0x12, 0x0D}},
};

#define GLYPH_COUNT (sizeof(GLYPHS) / sizeof(GLYPHS[0]))

static const Glyph *find_glyph(char c) {
  for (size_t i = 0; i < GLYPH_COUNT; i++) {
    if (GLYPHS[i].c == c) {
      return &GLYPHS[i];
    }
  }
  return NULL;
}

static void draw_char(int x, int y, char c, int scale) {
  const Glyph *g = find_glyph(c);
  if (!g) {
    return;
  }
  for (int row = 0; row < FONT_HEIGHT; row++) {
    unsigned char bits = g->rows[row];
    for (int col = 0; col < FONT_WIDTH; col++) {
      if ((bits >> (FONT_WIDTH - 1 - col)) & 0x1U) {
        display_fill_rect(x + col * scale, y + row * scale, scale, scale, true);
      }
    }
  }
}

int font_text_width(const char *text, int scale) {
  int count = 0;
  for (const char *p = text; *p; p++) {
    count++;
  }
  if (count == 0) {
    return 0;
  }
  /* Each char cell is FONT_WIDTH wide plus 1px spacing, except no trailing spacing
   * after the last character. */
  return count * (FONT_WIDTH + 1) * scale - scale;
}

void font_draw_text(int x, int y, const char *text, int scale) {
  int cursor_x = x;
  for (const char *p = text; *p; p++) {
    draw_char(cursor_x, y, *p, scale);
    cursor_x += (FONT_WIDTH + 1) * scale;
  }
}
