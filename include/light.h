#pragma once
#include <stdint.h>

/* LP5562 LED driver: LCD backlight plus the RGB status LED. Values are 0-255. */
void light_init(void);
void light_backlight(uint8_t level);
void light_rgb(uint8_t r, uint8_t g, uint8_t b);
