/* Home: the hen's yard, with the time and battery. */
#include "apps.h"
#include "notify.h"
#include "rtc.h"
#include "storage.h"
#include "str.h"
#include "sys.h"
#include "systick.h"
#include <stddef.h>
#include <string.h>

typedef enum { Stand, Walk, Peck, Sleep, Seek, Eat } Mood;

#define GROUND_Y 58

static Mood mood;
static int hen_x = 30, dir = 1;
static uint32_t mood_until;
static uint32_t bubble_until;
static const char *bubble;
static uint32_t last_touch;
static bool card_present;
static bool night;

/* Corn: Down drops a kernel ahead of her; she trots over and eats it. */
static int corn_x = -1, corn_y, corn_speed;
static uint32_t hearts_until;
static int meals; /* since startup */

static const char *const SAYINGS[] = {"bok!",       "bok bok?",   "b'kaw!",    "got corn?",
                                      "nice radio", "peck peck",  "who's there?", "cluck yeah"};

static bool charging(void);

/* Up: a line to suit the moment, or something random. */
static const char *chatter(void) {
  if (random_below(3) == 0) {
    if (night) {
      return "bedtime?";
    }
    if (charging()) {
      return "charging!";
    }
  }
  return SAYINGS[random_below(sizeof SAYINGS / sizeof SAYINGS[0])];
}

static void say(const char *text) {
  bubble = text;
  bubble_until = systick_millis() + 1800U;
}

static bool charging(void) {
  return ui_battery()->valid && ui_battery()->milliamps > 10;
}

static bool battery_low(void) {
  return ui_battery()->valid && ui_battery()->percent <= 15 && !charging();
}

/* Says something when the charger is connected, and now and then while the battery is low. */
static void notice_battery(uint32_t now) {
  static bool was_charging;
  static uint32_t next_moan;
  if (charging() != was_charging) {
    was_charging = !was_charging;
    last_touch = now;
    mood_until = now;
    say(was_charging ? "mmm, volts" : "bye, charger");
  }
  if (battery_low() && (int32_t)(now - next_moan) >= 0) {
    next_moan = now + 15000U;
    say("so hungry...");
  }
}

static void drop_corn(void) {
  if (corn_x >= 0) {
    return;
  }
  int ahead = 24 + (int)random_below(30);
  corn_x = hen_x + HEN_W / 2 + dir * ahead;
  if (corn_x < 8 || corn_x > CANVAS_W - 10) { /* no room: behind her instead */
    dir = -dir;
    corn_x = hen_x + HEN_W / 2 + dir * ahead;
  }
  corn_y = 12;
  corn_speed = 0;
  mood = Seek;
}

static void chase_corn(uint32_t now, uint32_t f) {
  if (corn_x < 0) {
    return;
  }
  if (corn_y < GROUND_Y - 6) {
    corn_speed++;
    corn_y += corn_speed / 2;
    corn_y = corn_y > GROUND_Y - 6 ? GROUND_Y - 6 : corn_y;
  }
  if (mood == Eat) {
    if ((int32_t)(now - mood_until) >= 0) {
      static const Note YUM[] = {{880, 40}, {1175, 40}, {1568, 70}, {0, 0}};
      corn_x = -1;
      meals++;
      mood = Stand;
      mood_until = now + 1500U;
      hearts_until = now + 1500U;
      say(meals % 5 == 0 ? "so full!" : meals % 2 ? "yum!" : "more?");
      notify_tune(YUM);
      notify_haptic(20);
    }
    return;
  }
  mood = Seek;
  int beak = dir > 0 ? hen_x + HEN_W - 1 : hen_x;
  int gap = corn_x - beak;
  if (gap > -3 && gap < 3) {
    if (corn_y == GROUND_Y - 6) {
      mood = Eat;
      mood_until = now + 900U;
    }
    return;
  }
  int want = gap > 0 ? 1 : -1;
  if (want != dir) { /* step back until the kernel is in front of the beak */
    hen_x += want;
  } else if (f % 3U) {
    hen_x += dir * 2;
  }
  hen_x = hen_x < 0 ? 0 : hen_x > CANVAS_W - HEN_W ? CANVAS_W - HEN_W : hen_x;
}

static void home_enter(void) {
  last_touch = systick_millis();
  card_present = storage_state() == StorageReady;
  if (sys_recovered_from_crash()) {
    ui_toast("Recovered from a crash");
  }
}

static void think(uint32_t now) {
  if (corn_x >= 0 || (int32_t)(now - mood_until) < 0) {
    return;
  }
  if (now - last_touch > (night || battery_low() ? 8000U : 20000U)) {
    mood = Sleep;
    mood_until = now + 1000U;
    return;
  }
  switch (random_below(4)) {
  case 0:
    mood = Stand;
    mood_until = now + 1200U + random_below(1500);
    break;
  case 1:
    mood = Peck;
    mood_until = now + 1500U;
    break;
  default:
    mood = Walk;
    mood_until = now + 1500U + random_below(2500);
    if (random_below(3) == 0) {
      dir = -dir;
    }
  }
}

SPRITE(CLOUD,
       "........######......",
       "......####oo####....",
       "..######oooooo#####.",
       ".####oooooooooo#####",
       "###ooooooooooooooo##",
       "##oooooooooooooooo##",
       "####################",
       ".##################.");

SPRITE(MOON,
       "....#####...",
       "..#####.....",
       ".####.......",
       ".####.......",
       "####........",
       "####........",
       "####........",
       "#####......#",
       ".#####....##",
       ".##########.",
       "..########..",
       "....####....");

SPRITE(HEART, ".##.##.", "#######", "#######", ".#####.", "..###..", "...#...");
SPRITE(CORN, "..##..", ".####.", "##o###", "##o###", "######", ".####.");

static void draw_scene(uint32_t f) {
  if (night) { /* a crescent moon and twinkling stars */
    canvas_sprite(100, 13, &MOON, false);
    static const unsigned char STAR[][2] = {{8, 16}, {27, 24}, {46, 14}, {63, 21}, {82, 15}, {121, 31}};
    for (unsigned i = 0; i < sizeof STAR / sizeof STAR[0]; i++) {
      int x = STAR[i][0], y = STAR[i][1];
      canvas_fill(x, y, 2, 2, Black);
      if ((f / 12U + i * 3U) % 9U == 0) {
        canvas_fill(x - 2, y, 6, 2, Black);
        canvas_fill(x, y - 2, 2, 6, Black);
      }
    }
  }
  /* Drifting clouds */
  for (int i = 0; i < 2 && !night; i++) {
    int x = (int)((f / (i ? 9U : 6U) + (uint32_t)i * 80U) % 168U) - 30;
    canvas_sprite(x, 13 + i * 6, &CLOUD, false);
  }
  /* Ground, tufts and seeds */
  canvas_fill(0, GROUND_Y, CANVAS_W, 2, Black);
  static const unsigned char TUFT[] = {6, 41, 77, 112};
  for (unsigned i = 0; i < sizeof TUFT; i++) {
    int sway = wave(f * 3U + TUFT[i], 1);
    for (int x = TUFT[i]; x < TUFT[i] + 2; x++) {
      canvas_line(x - 1, GROUND_Y - 1, x - 4 + sway, GROUND_Y - 5, Black);
      canvas_line(x + 1, GROUND_Y - 1, x + 1 + sway, GROUND_Y - 7, Black);
      canvas_line(x + 3, GROUND_Y - 1, x + 6 + sway, GROUND_Y - 5, Black);
    }
  }
  for (int x = 3; x < CANVAS_W; x += 11) {
    canvas_fill(x, GROUND_Y + 3 + (x % 2), 2, 1, Black);
  }
}

static void draw_battery(int x, int y) {
  const BatteryInfo *b = ui_battery();
  canvas_round_frame(x, y, 15, 8, 1, Black);
  canvas_fill(x + 15, y + 2, 2, 4, Black);
  if (!b->valid) {
    text_draw(x + 6, y + 1, "?", Black);
    return;
  }
  int fill = (b->percent * 11 + 50) / 100;
  fill = fill < 1 ? 1 : fill;
  if (b->milliamps > 10) { /* charging: the bar sweeps up from the real level */
    fill += (int)((ui_frame() / 4U) % (unsigned)(12 - fill));
  }
  canvas_fill(x + 2, y + 2, fill, 4, Black);
}

static void home_draw(void) {
  uint32_t now = systick_millis(), f = ui_frame();
  char s[24] = "";
  DateTime t;
  night = false;
  if (rtc_get(&t)) {
    night = t.hour >= 20 || t.hour < 6;
    /* Drawn in parts, so the minutes stay still while the colon blinks. */
    char hour[4] = "", minute[4] = "";
    str_add_02(hour, t.hour);
    str_add_02(minute, t.minute);
    text_bold(2, 1, hour, Black);
    if (now / 500U % 2U) {
      text_draw(17, 1, ":", Black);
    }
    text_bold(20, 1, minute, Black);
  } else {
    text_bold(2, 1, "Bok OS", Black);
  }
  const BatteryInfo *b = ui_battery();
  if (b->valid) {
    s[0] = '\0';
    str_add_int(s, b->percent);
    str_add(s, "%");
    text_bold(107 - text_width(s) - b->percent / 100 - 2, 1, s, Black);
  }
  draw_battery(110, 1);
  if (card_present) { /* SD card */
    canvas_round_frame(74, 1, 6, 8, 0, Black);
    canvas_pixel(74, 1, White);
    canvas_fill(76, 3, 2, 2, Black);
  }
  canvas_fill(0, 10, CANVAS_W, 1, Black);

  draw_scene(f);
  notice_battery(now);
  think(now);
  chase_corn(now, f);
  if (corn_x >= 0) {
    canvas_sprite(corn_x - 3, corn_y, &CORN, false);
  }

  HenPose pose = {.step = -1, .mirror = dir < 0, .blink = f % 90U < 4U};
  if (mood == Walk) {
    if (f % 2U == 0) {
      hen_x += dir;
    }
    if (hen_x < 2 || hen_x > CANVAS_W - HEN_W - 2) {
      dir = hen_x < 2 ? 1 : -1;
    }
    pose.step = hen_x >= 0 ? hen_x / 3 : 0;
  } else if (mood == Seek) {
    pose.step = hen_x / 4;
  } else if (mood == Peck || mood == Eat) {
    uint32_t phase = f % (mood == Eat ? 11U : 22U);
    pose.head_drop = phase < (mood == Eat ? 7U : 11U) ? (phase < 5U ? (int)phase * 2 : 7) : 0;
    if (pose.head_drop > 7) {
      pose.head_drop = 7;
    }
  } else if (mood == Sleep) {
    pose.asleep = true;
    for (int i = 0; i < 3; i++) {
      int rise = (int)((f / 3U + (uint32_t)i * 9U) % 27U);
      int zx = dir > 0 ? hen_x + 29 + rise / 3 : hen_x - rise / 3;
      text_bold(zx + wave((uint32_t)rise * 12U, 2), 38 - rise, rise > 13 ? "Z" : "z", Black);
    }
  }
  hen_draw(hen_x, GROUND_Y - HEN_H, &pose);
  if ((int32_t)(now - hearts_until) < 0) {
    int rise = (int)(1500U - (hearts_until - now)) / 60;
    for (int i = 0; i < 2; i++) { /* behind her, clear of the speech bubble */
      int x = (dir > 0 ? hen_x - 2 : hen_x + HEN_W - 5) + (i ? dir * 9 : 0);
      canvas_sprite(x + wave((uint32_t)(rise * 10 + i * 90), 2), 36 - rise + i * 7, &HEART, false);
    }
  }

  if (bubble && (int32_t)(now - bubble_until) < 0) {
    int w = text_width(bubble) + (int)strlen(bubble) + 8;
    int x = dir > 0 ? hen_x + 28 : hen_x - w + 3;
    x = x < 1 ? 1 : x + w > 127 ? 127 - w : x;
    canvas_round_fill(x, 14, w, 13, 2, White);
    canvas_round_frame(x, 14, w, 13, 2, Black);
    text_bold(x + 4, 17, bubble, Black);
    int tail = dir > 0 ? hen_x + 28 : hen_x + 2;
    tail = tail < x + 3 ? x + 3 : tail > x + w - 6 ? x + w - 6 : tail;
    canvas_fill(tail, 26, 3, 1, White);
    canvas_line(tail - 1, 26, tail, 29, Black);
    canvas_line(tail + 3, 26, tail, 29, Black);
  }
}

static void home_event(const InputEvent *e) {
  if (e->type != InputPress) {
    return;
  }
  last_touch = systick_millis();
  if (mood == Sleep) {
    mood = Stand;
    mood_until = last_touch + 600U;
  }
  switch (e->button) {
  case ButtonOk:
    notify_haptic(15);
    notify_tune(TUNE_OK);
    nav_push(&MENU_SCREEN);
    break;
  case ButtonLeft:
  case ButtonRight:
    dir = e->button == ButtonRight ? 1 : -1;
    mood = Walk;
    mood_until = last_touch + 1500U;
    break;
  case ButtonUp: {
    static const Note BOK[] = {{700, 30}, {900, 40}, {0, 40}, {800, 30}, {500, 60}, {0, 0}};
    say(chatter());
    notify_tune(BOK);
    break;
  }
  case ButtonDown:
    drop_corn();
    break;
  default:
    break;
  }
}

const Screen HOME_SCREEN = {home_enter, NULL, home_draw, home_event, false};
