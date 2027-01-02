/*
 * The lock screen, and choosing a PIN.
 *
 * This keeps buttons from being pressed in a pocket and keeps a passer-by out. It is not
 * protection from someone with time and a cable: the SD card can be taken out and read, and
 * new firmware can always be installed (which is also how a forgotten PIN is fixed: delete
 * BOKOS/SETTINGS.BIN from the card).
 */
#include "apps.h"
#include "notify.h"
#include "rtc.h"
#include "settings.h"
#include "str.h"
#include "systick.h"
#include <stddef.h>
#include <string.h>

#define TRIES 5
#define WAIT_MS 30000U
#define SHAKE_MS 350U

typedef struct {
  uint8_t keys[PIN_MAX];
  int len;
} Pin;

static Pin typed;
static uint32_t typed_at;
static int wrong;          /* in a row */
static uint32_t wait_from; /* when the last of TRIES wrong ones was entered */
static uint32_t shake_from;
static bool shaking;
static int backs;

static uint32_t hash(const Pin *p) { /* so the file doesn't show the PIN at a glance */
  uint32_t h = 2166136261U;
  for (int i = 0; i < p->len; i++) {
    h = (h ^ p->keys[i]) * 16777619U;
  }
  return h;
}

static bool is_arrow(Button b) {
  return b == ButtonUp || b == ButtonDown || b == ButtonLeft || b == ButtonRight;
}

/* Arrows add, Back removes. */
static void pin_event(Pin *p, const InputEvent *e) {
  if (e->type == InputPress && is_arrow(e->button) && p->len < PIN_MAX) {
    p->keys[p->len++] = (uint8_t)e->button;
    notify_haptic(10);
  } else if (ui_tap(e, ButtonBack) && p->len > 0) {
    p->len--;
  }
  typed_at = systick_millis();
}

static void draw_dots(int cx, int y, const Pin *p) {
  int n = p->len < PIN_MIN ? PIN_MIN : p->len;
  int dx = 0;
  if (shaking) {
    uint32_t t = systick_millis() - shake_from;
    shaking = t < SHAKE_MS;
    dx = shaking ? wave(t * 2U, 4) : 0;
  }
  for (int i = 0; i < n; i++) {
    int x = cx - n * 5 + i * 10 + dx;
    if (i < p->len) {
      canvas_round_fill(x, y, 7, 7, 2, Black);
    } else {
      canvas_round_frame(x, y, 7, 7, 2, Black);
    }
  }
}

static void shake(void) {
  shaking = true;
  shake_from = systick_millis();
  notify_haptic(120);
  notify_tune(TUNE_LOSE);
}

static void draw_padlock(int x, int y) {
  canvas_round_frame(x + 2, y, 9, 10, 3, Black);
  canvas_round_frame(x + 3, y + 1, 7, 9, 2, Black);
  canvas_round_fill(x, y + 6, 13, 10, 2, Black);
  canvas_fill(x + 6, y + 9, 2, 4, White);
}

/* ---- lock screen ---- */

static uint32_t seconds_to_wait(void) {
  if (wrong < TRIES) {
    return 0;
  }
  uint32_t t = systick_millis() - wait_from;
  if (t >= WAIT_MS) {
    wrong = 0;
    return 0;
  }
  return (WAIT_MS - t + 999U) / 1000U;
}

static void lock_enter(void) {
  typed.len = 0;
  backs = 0;
}

static void lock_draw(void) {
  DateTime t;
  char s[32] = "";
  uint32_t now = systick_millis();
  if (now - typed_at > 5000U) { /* given up part way */
    typed.len = 0;
    backs = 0;
  }
  if (rtc_get(&t)) {
    str_add_02(s, t.hour);
    str_add(s, ":");
    str_add_02(s, t.minute);
    digits_draw(50, 5, s, Black);
  } else {
    text_big(50, 7, "Bok OS", 2, Black);
  }
  HenPose asleep = {.step = -1, .asleep = true};
  hen_draw(6, 5, &asleep);
  for (int i = 0; i < 2; i++) {
    int rise = (int)((ui_frame() / 4U + (uint32_t)i * 9U) % 18U);
    text_bold(36 + rise / 3, 14 - rise / 2, rise > 9 ? "Z" : "z", Black);
  }
  canvas_fill(0, 37, CANVAS_W, 2, Black);

  uint32_t wait = seconds_to_wait();
  if (settings.lock != LockPin) {
    draw_padlock(6, 44);
    text_bold(25, 42, backs ? "Again..." : "To unlock, press", Black);
    text_bold(25, 53, "Back 3 times", Black);
    for (int i = 0; i < 3; i++) {
      (i < backs ? canvas_round_fill(103 + i * 8, 54, 6, 6, 2, Black)
                 : canvas_round_frame(103 + i * 8, 54, 6, 6, 2, Black));
    }
  } else if (wait) {
    s[0] = '\0';
    str_add(s, "Wait ");
    str_add_int(s, (int)wait);
    str_add(s, " seconds");
    text_center(64, 42, "Too many tries", Black);
    text_center(64, 53, s, Black);
  } else {
    draw_padlock(6, 44);
    draw_dots(72, 43, &typed);
    text_center(72, 54, typed.len ? "then OK" : "Enter your PIN", Black);
  }
}

static void lock_event(const InputEvent *e) {
  if (settings.lock != LockPin) {
    if (ui_tap(e, ButtonBack)) {
      typed_at = systick_millis();
      notify_haptic(10);
      if (++backs >= 3) {
        notify_tune(TUNE_OK);
        ui_unlock();
      }
    } else if (e->type == InputPress && e->button != ButtonBack) {
      backs = 0;
    }
    return;
  }
  if (seconds_to_wait()) {
    return;
  }
  if (ui_tap(e, ButtonOk)) {
    if (typed.len == 0) {
      return;
    }
    if (typed.len == settings.pin_len && hash(&typed) == settings.pin_hash) {
      wrong = 0;
      notify_tune(TUNE_OK);
      ui_unlock();
      return;
    }
    wrong++;
    wait_from = systick_millis();
    shake();
    typed.len = 0;
  } else {
    pin_event(&typed, e);
  }
}

const Screen LOCK_SCREEN = {lock_enter, NULL, lock_draw, lock_event, false};

/* ---- choosing a PIN: typed twice ---- */

static Pin first, entry;
static bool repeating;

static void set_pin_enter(void) {
  entry.len = 0;
  repeating = false;
}

static void set_pin_draw(void) {
  ui_header(repeating ? "Once more" : "New PIN", NULL);
  text_center(64, 15, repeating ? "The same again" : "4 to 8 arrows", Black);
  draw_dots(64, 31, &entry);
  ui_hint(entry.len ? "Erase" : "Cancel", entry.len >= PIN_MIN ? "OK" : NULL, NULL);
}

static void set_pin_event(const InputEvent *e) {
  if (ui_tap(e, ButtonBack) && entry.len == 0) {
    nav_pop();
  } else if (!ui_tap(e, ButtonOk)) {
    pin_event(&entry, e);
  } else if (entry.len < PIN_MIN) {
    ui_toast("At least 4 presses");
  } else if (!repeating) {
    first = entry;
    entry.len = 0;
    repeating = true;
  } else if (entry.len == first.len && memcmp(entry.keys, first.keys, (size_t)first.len) == 0) {
    settings.pin_len = (uint8_t)entry.len;
    settings.pin_hash = hash(&entry);
    settings.lock = LockPin;
    settings_save();
    notify_tune(TUNE_FOUND);
    ui_toast("PIN is on");
    nav_pop();
  } else {
    shake();
    set_pin_enter();
    ui_toast("Those didn't match");
  }
}

const Screen SET_PIN_SCREEN = {set_pin_enter, NULL, set_pin_draw, set_pin_event, false};
