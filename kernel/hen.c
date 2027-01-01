/* The Bok OS hen, drawn for this project. Body, head and legs are separate so that a few
 * small sprites give walking, pecking, blinking and sleeping. */
#include "apps.h"
#include "display.h"
#include "systick.h"

SPRITE(BODY,
       ".##.....................",
       "#oo##...................",
       "#oooo##.....#########...",
       ".#ooooo#####ooooooooo#..",
       ".#oooooooooooooooooooo#.",
       "..#ooooooooooooooooooo#.",
       "..#ooooo#####ooooooooo#.",
       "..#oooo#ooooo###oooooo#.",
       "...#oooo#ooooooo#ooooo#.",
       "...#ooooo##oooo#ooooo#..",
       "....##ooooo####oooo##...",
       "......##ooooooooo##.....",
       "........#########.......");

SPRITE(HEAD,
       "....##.##.....",
       "...########...",
       "...#######....",
       "..##ooooo##...",
       "..#ooooooo#...",
       ".#ooooo##oo#..",
       ".#ooooo##oo##.",
       ".#ooooooooo#o#",
       ".#oooooooo####",
       ".#ooooooo###..",
       ".#ooooooo###..",
       ".#oooooooo#...",
       ".#oooooooo#...",
       "..oooooooo#...");

uint32_t random_below(uint32_t n) {
  static uint32_t s = 2463534242U;
  s ^= micros() << 7;
  s ^= s << 13;
  s ^= s >> 17;
  s ^= s << 5;
  return s % n;
}

static void leg(int x, int y, int swing, int lift) {
  canvas_line(x, y, x + swing, y + 4 - lift, Black);
  canvas_fill(x + swing, y + 4 - lift, 3, 1, Black);
}

void hen_draw(int x, int y, const HenPose *p) {
  int flip = p->mirror;
  int bob = p->step >= 0 && (p->step & 1) ? -1 : 0;
  /* Legs first, so the body covers their tops. */
  int ly = y + 21;
  static const signed char SWING[4] = {-2, 0, 2, 0};
  static const signed char LIFT[4] = {0, 0, 0, 2};
  if (!p->asleep) {
    int a = p->step >= 0 ? p->step & 3 : 1, b = p->step >= 0 ? (p->step + 2) & 3 : 1;
    int l1 = flip ? HEN_W - 13 : 10, l2 = flip ? HEN_W - 17 : 14;
    if (p->airborne) {
      leg(x + l1, ly - 1, -2, 1);
      leg(x + l2, ly - 1, -2, 1);
    } else {
      leg(x + l1, ly, flip ? -SWING[a] - 2 : SWING[a], p->step >= 0 ? LIFT[a] : 0);
      leg(x + l2, ly, flip ? -SWING[b] - 2 : SWING[b], p->step >= 0 ? LIFT[b] : 0);
    }
  }
  int by = y + 9 + bob + (p->asleep ? 4 : 0);
  canvas_sprite(flip ? x + 2 : x, by, &BODY, p->mirror);
  int drop = p->asleep ? 4 : p->head_drop;
  int hx = 12 + drop / 3, hy = by - 9 + drop;
  int headx = flip ? x + HEN_W - hx - 14 : x + hx;
  canvas_sprite(headx, hy, &HEAD, p->mirror);
  if (p->blink || p->asleep) {
    int ex = flip ? headx + 14 - 9 : headx + 7;
    canvas_fill(ex, hy + 5, 2, 1, White);
    canvas_fill(ex - 1, hy + 6, 4, 1, Black);
  }
}

void boot_animation(void) {
  /* The hen runs across and leaves the name behind her. */
  const char *name = "BOK OS";
  int name_x = (CANVAS_W - 70) / 2;
  for (int i = 0; i <= 44; i++) {
    int hx = -HEN_W + i * 4;
    canvas_clear();
    text_big(name_x, 12, name, 2, Black);
    canvas_fill(hx + 12, 8, CANVAS_W, 24, White); /* not reached yet */
    canvas_fill(0, 58, CANVAS_W, 1, Black);
    for (int g = 0; g < 8; g++) { /* dust */
      if (i > g * 5) {
        canvas_pixel(hx - g * 5, 56 - (g * i) % 4, Black);
      }
    }
    HenPose run = {.step = i / 2};
    hen_draw(hx, 33, &run);
    if (i > 30) {
      text_center(64, 40, "it will make you bok", Black);
    }
    display_flush(canvas_buffer());
    delay_ms(22);
  }
  delay_ms(350);
}
