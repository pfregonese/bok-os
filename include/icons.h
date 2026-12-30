#pragma once

#include <stdbool.h>
#include <stdint.h>

/*
 * Hand-drawn 8x8 1bpp menu icons -- same "grid comment above a hex transcription"
 * discipline as kernel/font.c, not generated or copied. One byte per row, bit7 =
 * leftmost column.
 */

#define ICON_SIZE 8
typedef uint8_t Icon[ICON_SIZE];

extern const Icon ICON_SUBGHZ;
extern const Icon ICON_IR;
extern const Icon ICON_NFC;
extern const Icon ICON_FILES;
extern const Icon ICON_FILE_ENTRY; /* a single file in a listing -- distinct from
                                       ICON_FILES (the folder, used for the Files app's
                                       own menu row), so a file listing doesn't show a
                                       folder icon next to every individual file */
extern const Icon ICON_ABOUT;
extern const Icon ICON_SETTINGS;

/* Draws an icon with its top-left at (x, y). scale=1 is native 8x8px, scale=2 doubles
 * every pixel, etc. `ink` mirrors font_draw_text_ex() -- pass false to draw an icon's
 * "on" pixels light-on-dark over an already-filled-solid background. */
void icon_draw(int x, int y, const Icon *icon, int scale, bool ink);
