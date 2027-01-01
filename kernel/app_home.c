/* Home: the hen's yard, with the time and battery. */
#include "apps.h"
#include "notify.h"
#include "rtc.h"
#include "storage.h"
#include "str.h"
#include "sys.h"
#include "systick.h"
#include <stddef.h>

typedef enum { Stand, Walk, Peck, Sleep } Mood;

#define GROUND_Y 58

static Mood mood;
static int hen_x = 30, dir = 1;
static uint32_t mood_until;
static uint32_t bubble_until;
static const char *bubble;
static uint32_t last_touch;
static bool card_present;

static const char *const SAYINGS[] = {"bok!",       "bok bok?",   "b'kaw!",    "got corn?",
                                      "nice radio", "peck peck",  "who's there?", "cluck yeah"};

static void say(const char *text) {
  bubble = text;
  bubble_until = systick_millis() + 1800U;
}

static void home_enter(void) {
  last_touch = systick_millis();
  card_present = storage_state() == StorageReady;
  if (sys_recovered_from_crash()) {
    ui_toast("Recovered from a crash");
  }
}

static void think(uint32_t now) {
  if ((int32_t)(now - mood_until) < 0) {
    return;
  }
  if (now - last_touch > 20000U) {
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

static void draw_scene(uint32_t f) {
  /* Drifting clouds */
  for (int i = 0; i < 2; i++) {
    int x = (int)((f / (i ? 9U : 6U) + (uint32_t)i * 80U) % 168U) - 30;
    int y = 15 + i * 7;
    canvas_line(x + 3, y + 5, x + 21, y + 5, Black);
    canvas_line(x + 5, y + 2, x + 8, y, Black);
    canvas_line(x + 8, y, x + 12, y, Black);
    canvas_line(x + 12, y, x + 15, y + 2, Black);
    canvas_line(x + 15, y + 2, x + 20, y + 2, Black);
    canvas_line(x + 5, y + 2, x + 3, y + 4, Black);
    canvas_line(x + 20, y + 2, x + 22, y + 4, Black);
  }
  /* Ground, tufts and seeds */
  canvas_fill(0, GROUND_Y, CANVAS_W, 1, Black);
  static const unsigned char TUFT[] = {6, 41, 77, 112};
  for (unsigned i = 0; i < sizeof TUFT; i++) {
    int sway = wave(f * 3U + TUFT[i], 1);
    int x = TUFT[i];
    canvas_line(x, GROUND_Y - 1, x - 2 + sway, GROUND_Y - 4, Black);
    canvas_line(x + 1, GROUND_Y - 1, x + 1 + sway, GROUND_Y - 5, Black);
    canvas_line(x + 2, GROUND_Y - 1, x + 4 + sway, GROUND_Y - 4, Black);
  }
  for (int x = 3; x < CANVAS_W; x += 11) {
    canvas_pixel(x, GROUND_Y + 2 + (x % 3), Black);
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
  int fill = b->percent * 11 / 100;
  if (b->milliamps > 10) { /* charging: the bar sweeps up from the real level */
    fill += (int)((ui_frame() / 4U) % (unsigned)(12 - fill));
  }
  canvas_fill(x + 2, y + 2, fill, 4, Black);
}

static void home_draw(void) {
  uint32_t now = systick_millis(), f = ui_frame();
  char s[24] = "";
  DateTime t;
  if (rtc_get(&t)) {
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
    text_right(107, 1, s, Black);
  }
  draw_battery(110, 1);
  if (card_present) { /* SD card */
    canvas_round_frame(74, 1, 6, 8, 0, Black);
    canvas_pixel(74, 1, White);
    canvas_fill(76, 3, 2, 2, Black);
  }
  canvas_fill(0, 10, CANVAS_W, 1, Black);

  draw_scene(f);
  think(now);

  HenPose pose = {.step = -1, .mirror = dir < 0, .blink = f % 90U < 4U};
  if (mood == Walk) {
    if (f % 2U == 0) {
      hen_x += dir;
    }
    if (hen_x < 2 || hen_x > CANVAS_W - HEN_W - 2) {
      dir = hen_x < 2 ? 1 : -1;
    }
    pose.step = hen_x >= 0 ? hen_x / 3 : 0;
  } else if (mood == Peck) {
    uint32_t phase = f % 22U;
    pose.head_drop = phase < 11U ? (phase < 5U ? (int)phase * 2 : 7) : 0;
    if (pose.head_drop > 7) {
      pose.head_drop = 7;
    }
  } else if (mood == Sleep) {
    pose.asleep = true;
    for (int i = 0; i < 3; i++) {
      int rise = (int)((f / 3U + (uint32_t)i * 9U) % 27U);
      int zx = dir > 0 ? hen_x + 24 + rise / 3 : hen_x - rise / 3;
      text_draw(zx + wave((uint32_t)rise * 12U, 2), 44 - rise, rise > 13 ? "Z" : "z", Black);
    }
  }
  hen_draw(hen_x, GROUND_Y - HEN_H, &pose);

  if (bubble && (int32_t)(now - bubble_until) < 0) {
    int w = text_width(bubble) + 8;
    int x = dir > 0 ? hen_x + 24 : hen_x - w + 2;
    x = x < 1 ? 1 : x + w > 127 ? 127 - w : x;
    canvas_round_fill(x, 14, w, 13, 2, White);
    canvas_round_frame(x, 14, w, 13, 2, Black);
    text_draw(x + 4, 17, bubble, Black);
    int tail = dir > 0 ? hen_x + 24 : hen_x + 2;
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
    mood_until = last_touch;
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
    say(SAYINGS[random_below(sizeof SAYINGS / sizeof SAYINGS[0])]);
    notify_tune(BOK);
    break;
  }
  case ButtonDown:
    mood = Peck;
    mood_until = last_touch + 1500U;
    break;
  default:
    break;
  }
}

const Screen HOME_SCREEN = {home_enter, NULL, home_draw, home_event, false};
