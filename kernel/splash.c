/* The startup animation: an egg drops in, wobbles, cracks and bursts; the hen jumps out and
 * the logo lands on top of her, letter by letter. OK skips it. */
#include "apps.h"
#include "display.h"
#include "notify.h"
#include "settings.h"
#include "systick.h"

#define FRAME_MS 20
#define GROUND 62
#define CX 64

/* ---- the egg ---- */

#define EGG_H 30
static const signed char EGG[EGG_H] = {4,  6,  7,  8,  9,  10, 11, 11, 12, 12, 13, 13, 13, 14, 14,
                                       14, 14, 14, 14, 14, 14, 14, 13, 13, 12, 12, 11, 9,  7,  5};
typedef enum { WholeEgg, TopHalf, BottomHalf } EggPart;

static int crack_row(int x) { /* a zigzag around the middle */
  static const signed char ZIG[8] = {0, 2, 4, 2, 0, -2, -4, -2};
  return 14 + ZIG[(x + 16) & 7];
}

/* lean: how far the tip is pushed sideways. cracked: how much of the crack shows, 0..28. */
static void egg(int cx, int bottom, int lean, int cracked, EggPart part) {
  for (int r = 0; r < EGG_H; r++) {
    int w = EGG[r];
    int near = EGG[r < 2 ? 0 : r - 2], far = EGG[r > EGG_H - 3 ? EGG_H - 1 : r + 2];
    int shift = lean * (EGG_H - r) / EGG_H;
    for (int x = -w; x <= w; x++) {
      int split = crack_row(x), ax = x < 0 ? -x : x;
      if ((part == TopHalf && r > split) || (part == BottomHalf && r < split)) {
        continue;
      }
      bool edge = r < 2 || r >= EGG_H - 2 || ax > w - 2 || ax > near || ax > far;
      bool crack = r >= split && r <= split + 2 && x + 14 < cracked;
      bool speckle = (r == 7 && ax == 3) || (r == 22 && (x == 5 || x == 6)) || (r == 21 && x == -7);
      canvas_pixel(cx + x + shift, bottom - EGG_H + r, edge || crack || speckle ? Black : White);
    }
  }
}

/* ---- helpers ---- */

static int shake; /* frames left */

static void ground(void) {
  canvas_fill(0, GROUND, CANVAS_W, 2, Black);
}

static void dust(int cx, int age) { /* puffs to both sides after something lands */
  if (age < 0 || age > 7) {
    return;
  }
  for (int side = -1; side <= 1; side += 2) {
    for (int i = 0; i < 3; i++) {
      int size = age < 4 ? 3 : 2;
      canvas_fill(cx + side * (12 + age * (i + 2)), GROUND - 3 - i * age / 2, size, size, Black);
    }
  }
}

static void rays(int cx, int cy, int from, int to) {
  static const signed char DIR[12][2] = {{16, 0},  {14, 8},   {8, 14},  {0, 16},  {-8, 14}, {-14, 8},
                                         {-16, 0}, {-14, -8}, {-8, -14}, {0, -16}, {8, -14}, {14, -8}};
  for (int i = 0; i < 12; i++) {
    int dx = DIR[i][0], dy = DIR[i][1];
    for (int thick = 0; thick < 2; thick++) {
      canvas_line(cx + dx * from / 16 + thick, cy + dy * from / 16, cx + dx * to / 16 + thick,
                  cy + dy * to / 16, Black);
    }
  }
}

/* Shows the frame. True if OK was pressed. */
static bool show(void) {
  display_flush(canvas_buffer());
  delay_ms(FRAME_MS);
  InputEvent e;
  bool skip = false;
  while (input_get(&e)) {
    skip = skip || (e.button == ButtonOk && e.type == InputPress);
  }
  canvas_clear();
  return skip;
}

/* ---- the logo ---- */

#define LOGO_Y 5
#define LETTERS 5
static const struct {
  char text[2];
  unsigned char x;
} LOGO[LETTERS] = {{"B", 9}, {"O", 29}, {"K", 49}, {"O", 78}, {"S", 98}};
#define LETTER_GAP 5 /* frames between letters */
#define LETTER_FALL 5

static void logo(int t) {
  for (int i = 0; i < LETTERS; i++) {
    int age = t - i * LETTER_GAP;
    if (age < 0) {
      continue;
    }
    static const signed char SETTLE[5] = {3, 1, -2, -1, 0};
    int y = age < LETTER_FALL ? -24 + (24 + LOGO_Y) * (age + 1) * (age + 1) / 36
                              : LOGO_Y + SETTLE[age - LETTER_FALL > 4 ? 4 : age - LETTER_FALL];
    if (age == LETTER_FALL) {
      notify_haptic(18);
      shake = 2;
    }
    for (int thick = 0; thick < 4; thick++) { /* five-pixel strokes */
      text_big(LOGO[i].x + (thick & 1) * 2, y + (thick >> 1), LOGO[i].text, 3, Black);
    }
  }
}

/* ---- the show ---- */

static bool egg_drop(void) {
  /* Height above the ground, frame by frame: a fall and two bounces. */
  static const unsigned char H[] = {62, 60, 56, 50, 42, 32, 20, 7, 0, 7, 12, 15, 16,
                                    15, 12, 7,  0,  3,  5,  5,  3, 0, 0, 0};
  int landed = -100;
  for (int f = 0; f < (int)sizeof H; f++) {
    if (H[f] == 0 && f > 0 && H[f - 1] > 0) {
      landed = f;
      notify_haptic(25);
    }
    ground();
    dust(CX, f - landed);
    egg(CX, GROUND - H[f], 0, 0, WholeEgg);
    if (show()) {
      return true;
    }
  }
  return false;
}

static bool egg_hatch(void) {
  for (int f = 0; f < 40; f++) {
    /* Three wobbles, each stronger than the last, with the crack growing each time. */
    int burst = f / 13, t = f % 13;
    int lean = t < 9 ? wave((uint32_t)t * 64U, 3 + burst * 2) : 0;
    if (t == 0) {
      notify_haptic(15 + (uint32_t)burst * 10U);
    }
    ground();
    egg(CX, GROUND, lean, burst * 12 + (t < 6 ? t : 6), WholeEgg);
    if (t < 9 && burst > 0) { /* rattle marks */
      for (int side = -1; side <= 1; side += 2) {
        int x = CX + side * (21 + burst * 2);
        canvas_line(x, 34, x + side * 4, 31, Black);
        canvas_line(x + side, 42, x + side * 6, 42, Black);
        canvas_line(x, 50, x + side * 4, 53, Black);
      }
    }
    if (show()) {
      return true;
    }
  }
  return false;
}

static bool hen_and_logo(void) {
  notify_haptic(90);
  notify_tune(TUNE_BOOT);
  for (int f = 0; f < 95; f++) {
    int sy = shake ? (shake-- & 1 ? 2 : 1) : 0;
    ground();
    /* Shell halves fly apart */
    egg(CX - f * 4, GROUND - 12 * f / 4 + f * f / 5, -f, 0, TopHalf);
    egg(CX + f * 4, GROUND - 8 * f / 4 + f * f / 5, f, 0, BottomHalf);
    /* The hen leaps up, lands, then trots left to make room for the tagline. */
    int leap = f < 14 ? f * (14 - f) / 3 : 0;
    int run = f < 18 ? 0 : f - 18 > 21 ? 42 : (f - 18) * 2;
    HenPose pose = {.step = -1, .airborne = leap > 0, .blink = f % 40 > 36};
    if (run > 0 && run < 42) {
      pose.step = run / 4;
      pose.mirror = true;
    }
    hen_draw(CX - HEN_W / 2 - run, GROUND - HEN_H - leap + sy / 2, &pose);
    dust(CX, f - 14);
    if (f < 9) {
      rays(CX, 40, 18 + f * 5, 26 + f * 8);
    }
    if (f >= 16) {
      logo(f - 16);
    }
    if (f >= 46) { /* typed out */
      static const char *const LINE[2] = {"it will make", "you bok"};
      for (int l = 0, left = f - 46; l < 2; l++) {
        char s[16];
        int n = 0;
        while (LINE[l][n] && left > 0) {
          s[n] = LINE[l][n];
          n++;
          left--;
        }
        s[n] = '\0';
        text_bold(46, 36 + l * 12, s, Black);
      }
    }
    if (f < 2) { /* flash */
      canvas_fill(0, 0, CANVAS_W, CANVAS_H, Invert);
    }
    if (f > 84) { /* cartoon iris closing on the hen */
      int r = (95 - f) * 11;
      for (int y = 0; y < CANVAS_H; y++) {
        for (int x = 0; x < CANVAS_W; x++) {
          int dx = x - 27, dy = y - 42;
          if (dx * dx + dy * dy > r * r) {
            canvas_pixel(x, y, Black);
          }
        }
      }
    }
    if (show()) {
      return true;
    }
  }
  return false;
}

void boot_animation(void) {
  canvas_clear();
  shake = 0;
  if (!settings.calm && !egg_drop() && !egg_hatch()) {
    hen_and_logo();
  }
  notify_silence();
}
