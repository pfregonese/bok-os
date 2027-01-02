/* The Bok OS hen, drawn for this project. Body, head and legs are separate so that a few
 * small sprites give walking, pecking, blinking and sleeping. */
#include "apps.h"
#include "display.h"
#include "settings.h"
#include "systick.h"

SPRITE(BODY,
       ".###..........................",
       "######........................",
       "##oo####......................",
       "##oooo####......##########....",
       "##ooooo########oooooooooo##...",
       ".##ooooo######ooooooooooo##...",
       ".##oooooooooooooooooooooo###..",
       "..##ooooooooooooooooooooo###..",
       "..##ooooo##oooooo##oooooo###..",
       "..##ooooo###oooo###oooooo##...",
       "...##ooooo########ooooooo##...",
       "...##oooooo######ooooooo##....",
       "....##ooooooooooooooooo###....",
       ".....###ooooooooooooo###......",
       "......################........",
       "........############..........");

SPRITE(HEAD,
       ".....##..##......",
       "....########.....",
       "....########.....",
       "...##########....",
       "..###oooooo##....",
       ".###oooooooo##...",
       ".##oooooo##o##...",
       ".##oooooo##o###..",
       ".##oooooo##o#####",
       ".##ooooooooo#####",
       ".##ooooooooo####.",
       ".##ooooooooo###..",
       ".##ooooooooo###..",
       ".##oooooooooo##..",
       ".##oooooooooo##..",
       ".##oooooooooo##..",
       "..oooooooooooo#..",
       "..ooooooooooo....");

SPRITE(WING,
       "....######",
       "..########",
       ".####oo###",
       "###ooo###.",
       "######....");

SPRITE(CROWN,
       "##..##..##",
       "##.####.##",
       "##########",
       "##########");

SPRITE(CHICK,
       "...####....",
       "..######...",
       ".##ooo###..",
       ".##ooooo##.",
       ".##oo##o###",
       ".##oooooo#.",
       "..##ooo##..",
       "..######...");

static const struct {
  uint16_t meals;
  const char *name;
} LEVELS[HEN_LEVELS] = {{0, "Hatchling"}, {5, "Pullet"},   {15, "Layer"}, {30, "Dancer"},
                        {60, "Mother hen"}, {100, "Boss hen"}, {200, "Legend"}};

int hen_level(void) {
  int l = 1;
  while (l < HEN_LEVELS && settings.meals >= LEVELS[l].meals) {
    l++;
  }
  return l;
}

const char *hen_rank(int level) {
  return LEVELS[level - 1].name;
}

int hen_meals_for(int level) {
  return LEVELS[level - 1].meals;
}

void chick_draw(int x, int y, bool mirror, int step) {
  for (int i = 0; i < 2; i++) {
    int lift = step >= 0 && ((step >> 1) + i) % 2 ? 1 : 0;
    canvas_fill(x + 3 + i * 3, y + 7, 2, 3 - lift, Black);
  }
  canvas_sprite(x, y - (step >= 0 && step % 2 ? 1 : 0), &CHICK, mirror);
}

uint32_t random_below(uint32_t n) {
  static uint32_t s = 2463534242U;
  s ^= micros() << 7;
  s ^= s << 13;
  s ^= s >> 17;
  s ^= s << 5;
  return s % n;
}

/* Outlines are two pixels thick: single-pixel lines are hard to see on the real LCD. */
static void leg(int x, int y, int swing, int lift) {
  canvas_line(x, y, x + swing, y + 4 - lift, Black);
  canvas_line(x + 1, y, x + 1 + swing, y + 4 - lift, Black);
  canvas_fill(x + swing, y + 4 - lift, 5, 2, Black);
}

void hen_draw(int x, int y, const HenPose *p) {
  bool flip = p->mirror;
  int bob = p->step >= 0 && (p->step & 1) ? -1 : 0;
  /* Legs first, so the body covers their tops. */
  int ly = y + HEN_H - 6;
  static const signed char SWING[4] = {-3, 0, 3, 0};
  static const signed char LIFT[4] = {0, 0, 0, 2};
  if (!p->asleep) {
    int a = p->step >= 0 ? p->step & 3 : 1, b = p->step >= 0 ? (p->step + 2) & 3 : 1;
    int l1 = flip ? HEN_W - 15 : 10, l2 = flip ? HEN_W - 21 : 16;
    if (p->airborne) {
      leg(x + l1, ly - 1, -2, 1);
      leg(x + l2, ly - 1, -2, 1);
    } else {
      leg(x + l1, ly, flip ? -SWING[a] - 2 : SWING[a], p->step >= 0 ? LIFT[a] : 0);
      leg(x + l2, ly, flip ? -SWING[b] - 2 : SWING[b], p->step >= 0 ? LIFT[b] : 0);
    }
  }
  int by = y + 10 + bob + (p->asleep ? 5 : 0);
  canvas_sprite(flip ? x + HEN_W - 30 : x, by, &BODY, flip);
  /* Any lower and the open neck would hang out below the body. */
  int drop = p->asleep ? 4 : p->head_drop > 6 ? 6 : p->head_drop;
  int hx = 14 + drop / 3, hy = by - 10 + drop;
  int headx = flip ? x + HEN_W - hx - 17 : x + hx;
  canvas_sprite(headx, hy, &HEAD, flip);
  if (p->crown && drop == 0) {
    canvas_fill(flip ? headx + 4 : headx + 2, hy - 2, 11, 4, White);
    canvas_sprite(flip ? headx + 4 : headx + 3, hy - 3, &CROWN, flip);
  }
  if (p->flap) {
    int wx = flip ? x + HEN_W - 15 : x + 5;
    canvas_sprite(wx, by + ((systick_millis() / 70U) % 2U ? 1 : 7), &WING, !flip);
  }
  if (drop > 0) { /* the lowered neck covered the chest outline: put it back */
    const Sprite chest = {5, BODY.rows + 11};
    canvas_sprite(flip ? x + HEN_W - 30 : x, by + 11, &chest, flip);
    for (int i = 0; i < 2; i++) { /* and join it to the front of the neck */
      int top = hx + 13 + i, low = 23 + i;
      canvas_line(x + (flip ? HEN_W - 1 - top : top), hy + 14, x + (flip ? HEN_W - 1 - low : low),
                  by + 12, Black);
    }
  }
  if (p->blink || p->asleep) {
    int ex = flip ? headx + 6 : headx + 9;
    canvas_fill(ex, hy + 6, 2, 3, White);
    canvas_fill(flip ? ex : ex - 2, hy + 7, 4, 2, Black); /* clear of the beak */
  }
}
