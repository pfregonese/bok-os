/* Clock and stopwatch on two pages, and the screen that sets the time. */
#include "apps.h"
#include "notify.h"
#include "rtc.h"
#include "str.h"
#include "systick.h"
#include <stddef.h>

static const char *const MONTHS[] = {"January", "February", "March",     "April",   "May",      "June",
                                     "July",    "August",   "September", "October", "November", "December"};

static int page;
static int slide_q8; /* animated page position */
static bool running;
static uint32_t started, banked; /* ms */

static uint32_t elapsed(void) {
  return banked + (running ? systick_millis() - started : 0);
}

static void clock_page(int x) {
  DateTime t;
  char s[24] = "";
  if (!rtc_get(&t)) {
    text_center(x + 64, 24, "The time isn't set", Black);
    text_center(x + 64, 38, "OK to set it", Black);
    return;
  }
  str_add_02(s, t.hour);
  str_add(s, ":");
  str_add_02(s, t.minute);
  int w = digits_width(s);
  digits_draw(x + 64 - w / 2, 15, s, Black);
  /* The seconds run along a line under the time */
  canvas_fill(x + 34, 40, 60, 1, Black);
  canvas_fill(x + 34, 39, t.second + 1, 3, Black);
  s[0] = '\0';
  str_add(s, MONTHS[t.month - 1]);
  str_add(s, " ");
  str_add_int(s, t.day);
  str_add(s, ", ");
  str_add_int(s, t.year);
  text_center(x + 64, 47, s, Black);
}

static void stopwatch_page(int x) {
  uint32_t ms = elapsed();
  char s[16] = "";
  uint32_t min = ms / 60000U;
  str_add_02(s, (int)(min % 100U));
  str_add(s, ":");
  str_add_02(s, (int)(ms / 1000U % 60U));
  int w = digits_width(s);
  digits_draw(x + 58 - w / 2, 15, s, Black);
  s[0] = '\0';
  str_add(s, ".");
  str_add_02(s, (int)(ms / 10U % 100U));
  text_bold(x + 62 + w / 2, 28, s, Black);
  text_center(x + 64, 43, running ? "OK: stop" : ms ? "OK: go   Down: clear" : "OK: start", Black);
}

static void clock_draw(void) {
  int diff = page * 256 - slide_q8;
  slide_q8 = diff > -6 && diff < 6 ? page * 256 : slide_q8 + diff / 3;
  int x = -slide_q8 * CANVAS_W / 256;
  ui_header(page ? "Stopwatch" : "Clock", NULL);
  clock_page(x);
  stopwatch_page(x + CANVAS_W);
  for (int i = 0; i < 2; i++) {
    canvas_round_fill(58 + i * 8, 58, 5, 5, 1, Black);
    if (i != page) {
      canvas_fill(59 + i * 8, 59, 3, 3, White);
    }
  }
}

static void clock_event(const InputEvent *e) {
  if (ui_step(e, ButtonRight) || ui_step(e, ButtonLeft)) {
    page = e->button == ButtonRight;
  } else if (ui_step(e, ButtonOk) && e->type == InputPress) {
    notify_haptic(15);
    if (page == 0) {
      nav_push(&SET_TIME_SCREEN);
    } else if (running) {
      banked = elapsed();
      running = false;
    } else {
      started = systick_millis();
      running = true;
    }
  } else if (ui_tap(e, ButtonDown) && page == 1 && !running) {
    banked = 0;
  } else if (ui_tap(e, ButtonBack)) {
    notify_tune(TUNE_BACK);
    nav_pop();
  }
}

const Screen CLOCK_SCREEN = {NULL, NULL, clock_draw, clock_event, true};

/* ---- set time ---- */

static DateTime edit;
static int field;

static void set_enter(void) {
  if (!rtc_get(&edit)) {
    edit = (DateTime){2027, 1, 1, 12, 0, 0};
  }
  field = 0;
}

static int days_in_month(int y, int m) {
  static const unsigned char DAYS[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return m == 2 && y % 4 == 0 ? 29 : DAYS[m - 1];
}

static void set_draw(void) {
  ui_header("Set time", NULL);
  const int value[5] = {edit.hour, edit.minute, edit.day, edit.month, edit.year};
  static const unsigned char X[5] = {44, 69, 19, 49, 85};
  static const unsigned char Y[5] = {21, 21, 39, 39, 39};
  text_bold(62, 21, ":", Black);
  for (int i = 0; i < 5; i++) {
    char s[12] = "";
    if (i == 3) {
      str_add_n(s, MONTHS[value[i] - 1], 3);
    } else {
      str_add_02(s, value[i]);
    }
    int w = text_bold_width(s);
    text_bold(X[i], Y[i], s, Black);
    if (i == field) {
      canvas_round_fill(X[i] - 3, Y[i] - 3, w + 6, 13, 2, Invert);
      int c = X[i] + w / 2, bounce = (int)(ui_frame() / 8U % 2U);
      canvas_line(c - 2, Y[i] - 5 - bounce, c, Y[i] - 7 - bounce, Black);
      canvas_line(c, Y[i] - 7 - bounce, c + 2, Y[i] - 5 - bounce, Black);
    }
  }
  ui_hint("Cancel", "Save", NULL);
}

static void step_field(int d) {
  int *v[5] = {&edit.hour, &edit.minute, &edit.day, &edit.month, &edit.year};
  const int lo[5] = {0, 0, 1, 1, 2024};
  const int hi[5] = {23, 59, days_in_month(edit.year, edit.month), 12, 2099};
  int n = *v[field] + d;
  *v[field] = n < lo[field] ? hi[field] : n > hi[field] ? lo[field] : n;
  int last = days_in_month(edit.year, edit.month);
  edit.day = edit.day > last ? last : edit.day;
}

static void set_event(const InputEvent *e) {
  if (ui_step(e, ButtonUp) || ui_step(e, ButtonDown)) {
    step_field(e->button == ButtonUp ? 1 : -1);
  } else if (ui_step(e, ButtonRight) || ui_step(e, ButtonLeft)) {
    field = (field + (e->button == ButtonRight ? 1 : 4)) % 5;
    notify_haptic(8);
  } else if (ui_tap(e, ButtonOk)) {
    edit.second = 0;
    ui_toast(rtc_set(&edit) ? "Time saved" : "Clock didn't respond");
    nav_pop();
  } else if (ui_tap(e, ButtonBack)) {
    nav_pop();
  }
}

const Screen SET_TIME_SCREEN = {set_enter, NULL, set_draw, set_event, true};
