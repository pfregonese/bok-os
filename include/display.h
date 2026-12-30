#pragma once

#include <stdbool.h>
#include <stdint.h>

#define DISPLAY_WIDTH 128
#define DISPLAY_HEIGHT 64

void display_init(void);

void display_clear(void);
void display_set_pixel(int x, int y, bool on);
void display_fill_rect(int x, int y, int w, int h, bool on);

/* Pushes the whole framebuffer to the panel. Nothing appears on screen until this runs --
 * display_set_pixel()/display_clear() only touch RAM. */
void display_flush(void);

/* Re-sends SET_EV with a new contrast value (0-63, masked). Contrast is glass-calibrated
 * per physical unit -- display_init()'s fixed guess may be far enough off on a given unit
 * to look essentially blank despite the display being otherwise fully functional. */
void display_set_contrast(uint8_t level);
