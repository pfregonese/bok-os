#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Hardware-free drawing into a 128x64 1bpp framebuffer (8 pages of 128 bytes, bit 0 = top). */
#define CANVAS_W 128
#define CANVAS_H 64
#define CANVAS_BYTES (CANVAS_W * CANVAS_H / 8)

typedef enum { White, Black, Invert } Ink;

uint8_t *canvas_buffer(void);
void canvas_clear(void);
/* Limits drawing to rows [y0, y1); canvas_clear() resets it. */
void canvas_clip(int y0, int y1);
void canvas_pixel(int x, int y, Ink ink);
void canvas_fill(int x, int y, int w, int h, Ink ink);
void canvas_frame(int x, int y, int w, int h, Ink ink);
/* Corners cut by one pixel (r=1) or a small curve (r=2). */
void canvas_round_fill(int x, int y, int w, int h, int r, Ink ink);
void canvas_round_frame(int x, int y, int w, int h, int r, Ink ink);
void canvas_line(int x0, int y0, int x1, int y1, Ink ink);
void canvas_circle(int cx, int cy, int r, Ink ink);

/* Sprites are drawn as text: '#' black, 'o' white, anything else transparent. What you see
 * in the source is what appears on the screen. */
typedef struct {
  uint8_t h;
  const char *const *rows;
} Sprite;
#define SPRITE(name, ...)                                                                    \
  static const char *const name##_rows[] = {__VA_ARGS__};                                    \
  const Sprite name = {sizeof(name##_rows) / sizeof(name##_rows[0]), name##_rows}
void canvas_sprite(int x, int y, const Sprite *s, bool mirror);

/* Text: y is the top of the capitals, which are 7px tall; descenders use 2px more. */
#define TEXT_H 7
void text_draw(int x, int y, const char *s, Ink ink);
void text_bold(int x, int y, const char *s, Ink ink);
void text_big(int x, int y, const char *s, int scale, Ink ink);
int text_width(const char *s);
int text_bold_width(const char *s);
/* Bold, like everything that should be readable at a glance: one-pixel strokes are hard to see
 * on the real LCD. text_center falls back to thin if bold would be too wide. */
void text_center(int cx, int y, const char *s, Ink ink);
void text_right(int right, int y, const char *s, Ink ink);
/* Cuts off at max_w pixels. */
void text_fit(int x, int y, const char *s, int max_w, Ink ink);
/* A label on the left and its value on the right; the value goes thin if space is short. */
void text_pair(int x, int right, int y, const char *label, const char *value, Ink ink);
/* Large rounded digits, 11x20 each plus ':' , for clocks. */
void digits_draw(int x, int y, const char *s, Ink ink);
int digits_width(const char *s);

/* Integer math for animation (no floating point anywhere: the scheduler doesn't save FPU
 * registers). Q8 = 256 is 1.0. */
int ease_out(int t_q8);
int wave(uint32_t phase, int amplitude); /* smooth -a..a, one cycle per 256 */
