/*
 * The startup sequence. An egg falls out of the night sky, lands hard, and light breaks out
 * through the cracks; a giant hen rises in front of a turning sunburst and takes off; the logo
 * slams in; she drops back down to her normal size. The last frame lines up with the home
 * screen, so the yard simply carries on from there. About five seconds; OK skips it.
 */
#include "apps.h"
#include "display.h"
#include "light.h"
#include "notify.h"
#include "settings.h"
#include "systick.h"

#define FRAME_MS 20
#define GROUND 62
#define CX 64
#define CY 46 /* the middle of the egg when it stands on the ground */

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

/* ---- light and shade ---- */

/* On a one-bit screen grey is a pattern: level 0 is all White, 16 all Black. */
static Ink shade(int x, int y, int level) {
  static const unsigned char BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  return BAYER[y & 3][x & 3] < level ? Black : White;
}

/* Direction of every pixel from (CX, CY) as 0..255 once round, worked out in advance. */
static uint8_t angle[CANVAS_H][CANVAS_W];

static void measure_angles(void) {
  for (int y = 0; y < CANVAS_H; y++) {
    for (int x = 0; x < CANVAS_W; x++) {
      int dx = x - CX, dy = y - CY, ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
      int a = ax + ay == 0 ? 0 : ax > ay ? 32 * ay / ax : 64 - 32 * ax / ay; /* one quarter: 0..64 */
      angle[y][x] = (uint8_t)(dx >= 0 ? (dy >= 0 ? a : 256 - a) : (dy >= 0 ? 128 - a : 128 + a));
    }
  }
}

static int distance(int x, int y) { /* from (CX, CY); close enough to round */
  int ax = x < CX ? CX - x : x - CX, ay = y < CY ? CY - y : y - CY;
  int big = ax > ay ? ax : ay, small = ax > ay ? ay : ax;
  return big + small * 3 / 8;
}

/* Turning stripes of sun, paler towards the middle. fade 0 = full strength, 16 = gone. */
static void sunburst(int turn, int fade) {
  for (int y = 0; y < CANVAS_H; y++) {
    for (int x = 0; x < CANVAS_W; x++) {
      if ((angle[y][x] + turn) & 16) {
        int level = distance(x, y) / 7 - fade;
        canvas_pixel(x, y, shade(x, y, level > 9 ? 9 : level));
      }
    }
  }
}

static void set_light(int percent) { /* of the brightness that was chosen in Settings */
  int v = settings.brightness * 255 / 10 * percent / 100;
  light_backlight((uint8_t)(v > 255 ? 255 : v));
}

static void glow(int level) { /* the LED, warm */
  if (settings.led) {
    light_rgb((uint8_t)level, (uint8_t)(level / 4), 0);
  }
}

/* ---- helpers ---- */

static int shake; /* frames left */

/* Shifts the finished frame down for a knock that is felt as well as seen. */
static void apply_shake(void) {
  if (shake == 0) {
    return;
  }
  int by = shake & 1 ? 1 + shake / 3 : 0;
  shake--;
  uint8_t *fb = canvas_buffer();
  for (int x = 0; by && x < CANVAS_W; x++) {
    uint8_t carry = (uint8_t)(fb[x] & 1U ? 0xFFU >> (8 - by) : 0); /* repeat the top row */
    for (int page = 0; page < CANVAS_H / 8; page++) {
      uint8_t v = fb[page * CANVAS_W + x];
      fb[page * CANVAS_W + x] = (uint8_t)(v << by | carry);
      carry = (uint8_t)(v >> (8 - by));
    }
  }
}

/* Shows the frame. True if OK was pressed. */
static bool show(void) {
  apply_shake();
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

static void night(void) {
  canvas_fill(0, 0, CANVAS_W, CANVAS_H, Black);
}

static void stars(int f) {
  static const unsigned char STAR[][2] = {{7, 9},   {19, 30}, {31, 14}, {44, 5},  {52, 24}, {79, 8},
                                          {88, 29}, {97, 15}, {109, 5}, {118, 25}, {12, 46}, {112, 43}};
  for (unsigned i = 0; i < sizeof STAR / sizeof STAR[0]; i++) {
    int x = STAR[i][0], y = STAR[i][1];
    canvas_fill(x, y, 2, 2, White);
    if (((unsigned)f / 5U + i * 5U) % 11U == 0) {
      canvas_fill(x - 2, y, 6, 2, White);
      canvas_fill(x, y - 2, 2, 6, White);
    }
  }
}

static void dust(int cx, int age, Ink ink) { /* puffs to both sides after something lands */
  if (age < 0 || age > 8) {
    return;
  }
  for (int side = -1; side <= 1; side += 2) {
    for (int i = 0; i < 4; i++) {
      int size = age < 4 ? 4 : age < 7 ? 3 : 2;
      canvas_round_fill(cx + side * (12 + age * (i + 2)), GROUND - 4 - i * age * 2 / 3 + age * age / 10,
                        size, size, 1, ink);
    }
  }
}

/* ---- 1: falling ---- */

static bool fall(void) {
  enum { FRAMES = 32 };
  static const Note WHISTLE[] = {{1568, 90}, {1397, 90}, {1245, 90}, {1109, 90},
                                 {932, 90},  {784, 90},  {622, 120}, {0, 0}};
  notify_tune(WHISTLE);
  set_light(60);
  for (int f = 0; f < FRAMES; f++) {
    night();
    /* The sky rushing past: streaks that get longer as she picks up speed */
    for (int i = 0; i < 26; i++) {
      int depth = 1 + i % 3, speed = (2 + f / 4) * depth;
      int x = (i * 53 + 11) % CANVAS_W, len = 2 + f * depth / 7;
      int y = (((i * i * 29 + i * 11 - f * speed - f * f * depth / 8) % 90) + 90) % 90 - 14;
      canvas_fill(x, y, depth == 3 ? 2 : 1, len, White);
    }
    int y = f < 10 ? -30 + ease_out(f * 256 / 10) * 76 / 256 : 46; /* where its bottom is */
    int jolt = f > 12 ? (int)random_below(3) - 1 : 0;
    /* Flames: hot and solid near the shell, ragged and thin further up */
    for (int up = 0; up < 34 + f / 2; up++) {
      int w = (40 + f - up) * 15 / 44 + wave((uint32_t)(f * 60 + up * 22), 3);
      for (int dx = -w; dx <= w; dx++) {
        int ax = dx < 0 ? -dx : dx;
        int level = up * 15 / (30 + f / 2) + (w > 0 ? ax * 6 / w : 0) - 3;
        if (shade(CX + dx, y - 12 - up + f * 3, level) == White) {
          canvas_pixel(CX + dx + jolt, y - 12 - up, White);
        }
      }
    }
    canvas_round_fill(CX - 15 + jolt, y - 21, 31, 18, 2, White);
    egg(CX + jolt, y, wave((uint32_t)f * 30U, 3), 0, WholeEgg);
    glow(f * 3);
    if (show()) {
      return true;
    }
  }
  return false;
}

/* ---- 2: impact, 3: hatching ---- */

static void night_ground(void) {
  for (int y = GROUND; y < CANVAS_H; y++) {
    canvas_fill(0, y, CANVAS_W, 1, White);
  }
}

static bool impact(void) {
  static const Note BOOM[] = {{110, 60}, {82, 90}, {65, 160}, {0, 0}};
  notify_tune(BOOM);
  notify_haptic(140);
  set_light(100);
  shake = 11;
  for (int f = 0; f < 15; f++) {
    if (f >= 2) { /* before that, one blank bright frame: the flash */
      night();
      stars(f);
      int r = (f - 1) * 9;
      for (int thick = 0; thick < 6 - f / 3; thick++) { /* shock wave, flattened by the ground */
        canvas_circle(CX, GROUND, r + thick, White);
      }
      night_ground();
      for (int i = 0; i < 10; i++) { /* stones */
        int vx = (i * 7) % 19 - 9, vy = 7 + i * 5 % 6;
        int y = GROUND - vy * f / 2 + f * f / 4;
        canvas_fill(CX + vx * f / 2, y, 3, 3, y < GROUND ? White : Black);
      }
    }
    egg(CX, GROUND, f > 4 ? wave((uint32_t)(f - 4) * 50U, 4 - f / 4) : 0, 0, WholeEgg);
    dust(CX, f - 2, White);
    glow(100 - f * 6);
    if (show()) {
      return true;
    }
  }
  return false;
}

/* Light coming out of the egg: beams that widen, over a glow that reaches further out. */
static void beams(int f, int width, int reach) {
  for (int y = 0; y < GROUND; y++) {
    for (int x = 0; x < CANVAS_W; x++) {
      int d = distance(x, y);
      int a = (angle[y][x] + f * 2) & 31; /* eight of them */
      int off = a < 16 ? a : 32 - a;
      if (off < width && d < reach * 3) {
        canvas_pixel(x, y, shade(x, y, d * 11 / (reach * 3)));
      } else if (d < reach) {
        if (shade(x, y, d * 18 / reach) == White) {
          canvas_pixel(x, y, White);
        }
      }
    }
  }
}

static bool hatch(void) {
  static const Note THUMP[] = {{98, 50}, {0, 40}, {82, 60}, {0, 0}};
  static const Note RISE[] = {{262, 60}, {330, 60}, {392, 60}, {523, 60}, {659, 60}, {784, 90}, {0, 0}};
  static const unsigned char BEAT[] = {0, 13, 24};
  for (int f = 0; f < 46; f++) {
    int beats = 0, since = 99;
    for (int i = 0; i < 3; i++) {
      if (f >= BEAT[i]) {
        beats = i + 1;
        since = f - BEAT[i];
      }
    }
    if (since == 0) {
      notify_haptic(20 + (uint32_t)beats * 12U);
      if (beats < 3) {
        notify_tune(THUMP);
      }
    }
    if (f == 30) {
      notify_tune(RISE);
    }
    night();
    stars(f + 15);
    int pulse = since < 8 ? 8 - since : 0;
    int width = f < 24 ? 0 : (f - 22) * (f - 22) / 34;
    beams(f, width, 18 + beats * 3 + pulse * 2 + (f > 24 ? (f - 24) * 2 : 0));
    night_ground();
    int lean = since < 9 ? wave((uint32_t)since * 64U, 2 + beats * 2) : 0;
    if (f > 32) { /* it can't be held in any longer */
      lean = f & 1 ? 2 : -2;
    }
    egg(CX, GROUND, lean, beats * 9 + (since < 6 ? since : 6), WholeEgg);
    glow(20 + pulse * 10 + (f > 24 ? (f - 24) * 5 : 0));
    set_light(60 + pulse * 3 + (f > 24 ? f - 24 : 0));
    if (show()) {
      return true;
    }
  }
  return false;
}

/* ---- 4: the giant hen ---- */

/* Draws her twice normal size. Drawing her once on white and once on black tells the three
 * kinds of pixel apart: outline, filling, and not her at all. */
static void big_hen(int x, int y, const HenPose *pose) {
  enum { W = HEN_W + 4, H = HEN_H + 6 };
  static uint8_t on_white[H][W], on_black[H][W];
  static uint8_t keep[CANVAS_BYTES];
  uint8_t *fb = canvas_buffer();
  for (int i = 0; i < CANVAS_BYTES; i++) {
    keep[i] = fb[i];
  }
  for (int pass = 0; pass < 2; pass++) {
    canvas_fill(0, 0, W, H, pass ? Black : White);
    hen_draw(2, 4, pose);
    for (int r = 0; r < H; r++) {
      for (int c = 0; c < W; c++) {
        (pass ? on_black : on_white)[r][c] = fb[r / 8 * CANVAS_W + c] >> (r % 8) & 1U;
      }
    }
  }
  for (int i = 0; i < CANVAS_BYTES; i++) {
    fb[i] = keep[i];
  }
  for (int r = 0; r < H; r++) {
    for (int c = 0; c < W; c++) {
      if (on_white[r][c] == on_black[r][c]) {
        canvas_fill(x + c * 2, y + r * 2, 2, 2, on_white[r][c] ? Black : White);
      }
    }
  }
}

static bool reveal(void) {
  notify_haptic(110);
  notify_tune(TUNE_BOOT);
  set_light(130);
  glow(255);
  shake = 5;
  for (int f = 0; f < 34; f++) {
    if (f > 2) {
      sunburst(f * 2, f < 8 ? 8 - f : 0);
    }
    int out = f - 24; /* crouches, then she's off */
    int rise = f < 9 ? ease_out(f * 256 / 9) * 66 / 256 : 66;
    int y = CANVAS_H - rise + (f >= 9 && f < 15 ? wave((uint32_t)(f - 9) * 42U, 3) : 0);
    y += out < 0 ? 0 : out < 3 ? out * 3 : 9 - (out - 3) * (out - 2) * 5;
    HenPose pose = {.step = -1, .flap = f >= 9 && out < 0 ? f / 3 % 2 : out >= 3, .airborne = out >= 3,
                    .blink = f == 17 || f == 18};
    big_hen(CX - HEN_W - 2, y - 6, &pose);
    if (f < 14) { /* shell flying at you */
      egg(CX - 16 - f * 5, GROUND - 5 * f + f * f / 2, -f * 2, 0, TopHalf);
      egg(CX + 16 + f * 5, GROUND - 3 * f + f * f / 2, f * 2, 0, BottomHalf);
    }
    if (out == 3) {
      static const Note WHOOSH[] = {{523, 25}, {659, 25}, {784, 25}, {1047, 25}, {1319, 25}, {1568, 30}, {0, 0}};
      notify_tune(WHOOSH);
      notify_haptic(30);
    }
    glow(255 - f * 7);
    set_light(f < 10 ? 130 - f * 3 : 100);
    if (show()) {
      return true;
    }
  }
  return false;
}

/* ---- 5: the logo, and home ---- */

#define LOGO_Y 6
#define LETTERS 5
static const struct {
  char text[2];
  unsigned char x;
} LOGO[LETTERS] = {{"B", 9}, {"O", 29}, {"K", 49}, {"O", 78}, {"S", 98}};

/* One fat letter with a white rim, so it stands clear of whatever is behind it. */
static void letter(int i, int x, int y, int scale) {
  int fat = scale * 2 / 3;
  static const signed char RIM[4][2] = {{-2, -2}, {2, -2}, {-2, 2}, {2, 2}};
  for (int pass = scale > 5 ? 4 : 0; pass < 5; pass++) { /* no rim on the huge ones: too slow */
    int dx = pass < 4 ? RIM[pass][0] : 0, dy = pass < 4 ? RIM[pass][1] : 0;
    for (int thick = 0; thick < 4; thick += pass < 4 ? 3 : 1) {
      text_big(x + dx + (thick & 1) * fat, y + dy + (thick >> 1) * (fat / 2), LOGO[i].text, scale,
               pass < 4 ? White : Black);
    }
  }
}

/* A word arrives from right in front of your nose. age 0..5, then it stays put. */
static void word(int from, int to, int age, int lift) {
  static const unsigned char SCALE[5] = {12, 9, 7, 5, 4};
  if (age < 0) {
    return;
  }
  int scale = age < 5 ? SCALE[age] : 3;
  int middle = (LOGO[from].x + LOGO[to].x + 17) / 2;
  for (int i = from; i <= to; i++) {
    letter(i, middle + (LOGO[i].x - middle) * scale / 3, LOGO_Y + 11 - 11 * scale / 3 - lift, scale);
  }
  if (age == 5) {
    notify_haptic(45);
    shake = 6;
  }
}

/* A streak of light crossing the letters: thins their black where it passes. */
static void shine(int t) {
  for (int y = LOGO_Y - 1; y < LOGO_Y + 24; y++) {
    int x = t * 7 - 20 - y / 2;
    canvas_fill(x, y, 3, 1, White);
    canvas_fill(x + 5, y, 1, 1, White);
  }
}

static bool logo(void) {
  enum { SECOND = 8, LAND = 17, TYPE = 22, LEAVE = 62, FRAMES = 74 };
  static const Note SLAM[] = {{196, 40}, {131, 70}, {0, 0}};
  static const Note LAST[] = {{784, 50}, {1047, 50}, {1319, 50}, {1568, 160}, {0, 0}};
  static const Note BOK[] = {{700, 30}, {900, 40}, {0, 40}, {800, 30}, {500, 60}, {0, 0}};
  light_rgb(0, 0, 0);
  for (int f = 0; f < FRAMES; f++) {
    int leave = f - LEAVE;
    int lift = leave > 0 ? leave * leave : 0; /* the letters go up like a curtain */
    int floor = GROUND - (leave > 0 ? leave * 4 / (FRAMES - LEAVE - 1) : 0);
    if (f < 18) {
      sunburst(68 + f * 2, f);
    }
    canvas_fill(0, floor, CANVAS_W, 2, Black);
    word(0, 2, f, lift);
    word(3, 4, f - SECOND, lift);
    if (f == 5) {
      notify_tune(SLAM);
    }
    if (f == SECOND + 5) {
      notify_tune(LAST);
    }
    if (f >= TYPE + 8 && f < TYPE + 32) {
      shine(f - TYPE - 8);
    }
    /* She comes back down, at her usual size, and has something to say. */
    int since = f - LAND;
    if (since >= 0) {
      static const signed char DROP[] = {44, 36, 24, 9, 0, 5, 7, 5, 0};
      int up = since < (int)sizeof DROP ? DROP[since] : 0;
      if (since == 4) {
        notify_haptic(25);
      }
      int talk = f - TYPE - 12;
      HenPose pose = {.step = -1, .airborne = up > 0, .flap = up > 0, .blink = f % 30 > 27};
      if (talk >= 0 && talk < 16) {
        pose.head_drop = talk % 8 < 4 ? 2 : 0;
      }
      if (talk == 0) {
        notify_tune(BOK);
      }
      hen_draw(HOME_HEN_X - 14 + (leave > 0 ? leave * 14 / (FRAMES - LEAVE - 1) : 0), floor - HEN_H - up, &pose);
      dust(HOME_HEN_X + 2, since - 4, Black);
    }
    if (f >= TYPE && leave <= 0) { /* typed out */
      static const char *const LINE[2] = {"it will make", "you bok"};
      for (int l = 0, left = f - TYPE; l < 2; l++) {
        char s[16];
        int n = 0;
        while (LINE[l][n] && left > 0) {
          s[n] = LINE[l][n];
          n++;
          left--;
        }
        s[n] = '\0';
        text_bold(50, 37 + l * 12, s, Black);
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
  if (!settings.calm) {
    measure_angles();
    if (!fall() && !impact() && !hatch() && !reveal()) {
      logo();
    }
  }
  notify_silence();
  light_rgb(0, 0, 0);
  set_light(100);
}
