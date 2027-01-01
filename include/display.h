#pragma once

#include <stdbool.h>
#include <stdint.h>

#define DISPLAY_WIDTH 128
#define DISPLAY_HEIGHT 64

void display_init(void);

/* Pushes a whole framebuffer (kernel/canvas.c's layout, 1024 bytes) to the panel. */
void display_flush(const uint8_t *fb);

/* Re-sends SET_EV with a new contrast value (0-63, masked). Contrast is glass-calibrated
 * per physical unit -- display_init()'s fixed guess may be far enough off on a given unit
 * to look essentially blank despite the display being otherwise fully functional. */
void display_set_contrast(uint8_t level);
