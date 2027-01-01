#include "canvas.h"
#include <string.h>

static uint8_t fb[CANVAS_BYTES];
static int clip_top, clip_bottom = CANVAS_H;

uint8_t *canvas_buffer(void) {
  return fb;
}

void canvas_clear(void) {
  memset(fb, 0, sizeof fb);
  canvas_clip(0, CANVAS_H);
}

void canvas_clip(int y0, int y1) {
  clip_top = y0 < 0 ? 0 : y0;
  clip_bottom = y1 > CANVAS_H ? CANVAS_H : y1;
}

static void apply(uint8_t *p, uint8_t mask, Ink ink) {
  if (ink == Black) {
    *p |= mask;
  } else if (ink == White) {
    *p &= (uint8_t)~mask;
  } else {
    *p ^= mask;
  }
}

void canvas_pixel(int x, int y, Ink ink) {
  if (x >= 0 && x < CANVAS_W && y >= clip_top && y < clip_bottom) {
    apply(&fb[(y >> 3) * CANVAS_W + x], (uint8_t)(1U << (y & 7)), ink);
  }
}

void canvas_fill(int x, int y, int w, int h, Ink ink) {
  int x1 = x + w, y1 = y + h;
  x = x < 0 ? 0 : x;
  y = y < clip_top ? clip_top : y;
  x1 = x1 > CANVAS_W ? CANVAS_W : x1;
  y1 = y1 > clip_bottom ? clip_bottom : y1;
  while (y < y1) { /* a page at a time */
    int top = y & 7;
    int rows = 8 - top;
    if (rows > y1 - y) {
      rows = y1 - y;
    }
    uint8_t mask = (uint8_t)(((1U << rows) - 1U) << top);
    uint8_t *p = &fb[(y >> 3) * CANVAS_W];
    for (int i = x; i < x1; i++) {
      apply(&p[i], mask, ink);
    }
    y += rows;
  }
}

void canvas_frame(int x, int y, int w, int h, Ink ink) {
  canvas_round_frame(x, y, w, h, 0, ink);
}

/* Inset of each of the first rows, per corner radius. */
static int corner(int r, int row) {
  static const uint8_t r2[] = {2, 1};
  return r == 1 ? (row == 0) : r >= 2 && row < 2 ? r2[row] : 0;
}

void canvas_round_fill(int x, int y, int w, int h, int r, Ink ink) {
  for (int i = 0; i < r && i < h / 2; i++) {
    int in = corner(r, i);
    canvas_fill(x + in, y + i, w - 2 * in, 1, ink);
    canvas_fill(x + in, y + h - 1 - i, w - 2 * in, 1, ink);
  }
  canvas_fill(x, y + r, w, h - 2 * r, ink);
}

void canvas_round_frame(int x, int y, int w, int h, int r, Ink ink) {
  canvas_fill(x + r, y, w - 2 * r, 1, ink);
  canvas_fill(x + r, y + h - 1, w - 2 * r, 1, ink);
  int side = r == 0 ? 1 : r;
  canvas_fill(x, y + side, 1, h - 2 * side, ink);
  canvas_fill(x + w - 1, y + side, 1, h - 2 * side, ink);
  if (r >= 2) {
    canvas_pixel(x + 1, y + 1, ink);
    canvas_pixel(x + w - 2, y + 1, ink);
    canvas_pixel(x + 1, y + h - 2, ink);
    canvas_pixel(x + w - 2, y + h - 2, ink);
  }
}

void canvas_line(int x0, int y0, int x1, int y1, Ink ink) {
  int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
  int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
  int err = dx + dy;
  for (;;) {
    canvas_pixel(x0, y0, ink);
    if (x0 == x1 && y0 == y1) {
      return;
    }
    int e2 = 2 * err;
    if (e2 >= dy) {
      err += dy;
      x0 += sx;
    }
    if (e2 <= dx) {
      err += dx;
      y0 += sy;
    }
  }
}

void canvas_circle(int cx, int cy, int r, Ink ink) {
  int x = r, y = 0, err = 1 - r;
  while (x >= y) {
    const int px[] = {x, y, -y, -x, -x, -y, y, x};
    const int py[] = {y, x, x, y, -y, -x, -x, -y};
    for (int i = 0; i < 8; i++) {
      canvas_pixel(cx + px[i], cy + py[i], ink);
    }
    y++;
    if (err < 0) {
      err += 2 * y + 1;
    } else {
      x--;
      err += 2 * (y - x) + 1;
    }
  }
}

void canvas_sprite(int x, int y, const Sprite *s, bool mirror) {
  for (int row = 0; row < s->h; row++) {
    const char *p = s->rows[row];
    int w = mirror ? (int)strlen(p) : 0;
    for (int col = 0; p[col]; col++) {
      if (p[col] == '#' || p[col] == 'o') {
        canvas_pixel(x + (mirror ? w - 1 - col : col), y + row, p[col] == '#' ? Black : White);
      }
    }
  }
}

int ease_out(int t) { /* 1 - (1-t)^3 */
  if (t <= 0) {
    return 0;
  }
  if (t >= 256) {
    return 256;
  }
  int u = 256 - t;
  return 256 - ((u * u) >> 8) * u / 256;
}

int wave(uint32_t phase, int amplitude) { /* parabolic approximation of a sine */
  int p = (int)(phase & 0xFFU);
  int half = p & 0x7F;
  int v = half * (128 - half); /* 0..4096 */
  v = v * amplitude / 4096;
  return p < 128 ? v : -v;
}
