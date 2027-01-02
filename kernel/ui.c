#include "ui.h"
#include "apps.h"
#include "display.h"
#include "light.h"
#include "notify.h"
#include "settings.h"
#include "str.h"
#include "sys.h"
#include "systick.h"
#include <stddef.h>
#include <string.h>

#define STACK_DEPTH 14
#define TRANSITION_MS 240U
#define TOAST_MS 1500U
#define FRAME_MS 28U
#define LOCKED_TIMEOUT_MS 15000U

static const Screen *stack[STACK_DEPTH];
static int depth;
static int lock_depth; /* where the lock screen sits in the stack; 0 = unlocked */

static uint8_t previous[CANVAS_BYTES]; /* the outgoing screen's last frame */
static uint8_t composed[CANVAS_BYTES];
static uint32_t transition_start;
static int transition_dir; /* 1 = forward, -1 = back, 0 = none */

static uint32_t frame;
static uint32_t last_input;
static int backlight = -1; /* -1 forces the first write */
static bool asleep;
static bool force_bright;

static char toast[32];
static uint32_t toast_start;
static bool toast_on;

static uint8_t led_rgb[3];
static uint32_t led_until;
static bool led_on;

static BatteryInfo battery;

/* Buttons whose press the current screen saw. Without this, the release of the OK that opened
 * a screen would count as a tap inside it. */
static bool pressed_here[ButtonCount];

/* ------------------------------------------------------------------ navigation ---- */

static void begin_transition(int dir) {
  memcpy(previous, canvas_buffer(), CANVAS_BYTES);
  transition_dir = dir;
  transition_start = systick_millis();
  memset(pressed_here, 0, sizeof pressed_here);
}

void nav_push(const Screen *s) {
  if (depth >= STACK_DEPTH) {
    return;
  }
  if (depth > 0) {
    begin_transition(1);
    if (stack[depth - 1]->leave) {
      stack[depth - 1]->leave();
    }
  }
  stack[depth++] = s;
  if (s->enter) {
    s->enter();
  }
}

static void pop_to(int target) {
  if (target < lock_depth) {
    target = lock_depth; /* nothing gets past the lock screen except ui_unlock() */
  }
  if (target < 1 || depth <= target) {
    return;
  }
  begin_transition(-1);
  while (depth > target) {
    depth--;
    if (stack[depth]->leave) {
      stack[depth]->leave();
    }
  }
  if (stack[depth - 1]->enter) {
    stack[depth - 1]->enter();
  }
}

void nav_pop(void) {
  pop_to(depth - 1);
}

void nav_home(void) {
  pop_to(1);
}

void ui_lock(void) {
  if (lock_depth == 0 && depth > 0 && depth < STACK_DEPTH) {
    lock_depth = depth + 1;
    nav_push(&LOCK_SCREEN);
  }
}

void ui_unlock(void) {
  if (lock_depth) {
    int below = lock_depth - 1;
    lock_depth = 0;
    pop_to(below);
  }
}

bool ui_locked(void) {
  return lock_depth != 0;
}

/* Slides the front screen over the back one, which drifts at a third of the speed. */
static const uint8_t *compose(void) {
  uint32_t t = systick_millis() - transition_start;
  if (transition_dir == 0 || settings.calm || t >= TRANSITION_MS) {
    transition_dir = 0;
    return canvas_buffer();
  }
  int progress = ease_out((int)(t * 256U / TRANSITION_MS));
  const uint8_t *front = transition_dir > 0 ? canvas_buffer() : previous;
  const uint8_t *back = transition_dir > 0 ? previous : canvas_buffer();
  int edge = CANVAS_W * (transition_dir > 0 ? 256 - progress : progress) / 256;
  int drift = (CANVAS_W - edge) / 3;
  for (int page = 0; page < CANVAS_H / 8; page++) {
    const uint8_t *f = front + page * CANVAS_W, *b = back + page * CANVAS_W;
    uint8_t *out = composed + page * CANVAS_W;
    for (int x = 0; x < CANVAS_W; x++) {
      if (x >= edge) {
        out[x] = f[x - edge];
      } else if (x == edge - 1) {
        out[x] = 0xFF;
      } else {
        out[x] = x + drift < CANVAS_W ? b[x + drift] : 0;
      }
    }
  }
  return composed;
}

/* ------------------------------------------------------------------ feedback ---- */

void ui_toast(const char *text) {
  toast[0] = '\0';
  str_add_n(toast, text, (int)sizeof toast - 1);
  toast_start = systick_millis();
  toast_on = true;
}

static void draw_toast(void) {
  uint32_t t = systick_millis() - toast_start;
  if (!toast_on || t >= TOAST_MS) {
    toast_on = false;
    return;
  }
  int shown = t < 160U ? ease_out((int)(t * 256U / 160U))
              : t > TOAST_MS - 160U ? ease_out((int)((TOAST_MS - t) * 256U / 160U))
                                    : 256;
  bool bold = text_bold_width(toast) <= CANVAS_W - 16;
  int w = (bold ? text_bold_width(toast) : text_width(toast)) + 12;
  int x = (CANVAS_W - w) / 2, y = CANVAS_H - 18 * shown / 256;
  canvas_round_fill(x - 1, y - 1, w + 2, 17, 2, White);
  canvas_round_fill(x, y, w, 15, 2, Black);
  (bold ? text_bold : text_draw)(x + 6, y + 4, toast, White);
}

void ui_led(uint8_t r, uint8_t g, uint8_t b, uint32_t ms) {
  if (settings.led) {
    light_rgb(r, g, b);
    led_rgb[0] = r;
    led_rgb[1] = g;
    led_rgb[2] = b;
    led_until = systick_millis() + ms;
    led_on = true;
  }
}

static void update_led(void) {
  if (!led_on) {
    return;
  }
  int32_t left = (int32_t)(led_until - systick_millis());
  if (left <= 0) {
    led_on = false;
    light_rgb(0, 0, 0);
  } else if (left < 256) { /* fade out */
    light_rgb((uint8_t)(led_rgb[0] * left / 256), (uint8_t)(led_rgb[1] * left / 256),
              (uint8_t)(led_rgb[2] * left / 256));
  }
}

void ui_force_bright(bool on) {
  force_bright = on;
}

const BatteryInfo *ui_battery(void) {
  return &battery;
}

uint32_t ui_frame(void) {
  return frame;
}

static void update_backlight(void) {
  uint32_t idle = systick_millis() - last_input;
  uint32_t timeout = SETTINGS_TIMEOUTS[settings.timeout] * 1000U;
  if (lock_depth && timeout > LOCKED_TIMEOUT_MS) {
    timeout = LOCKED_TIMEOUT_MS;
  }
  int full = settings.brightness * 255 / 10;
  int target = full;
  asleep = false;
  if (force_bright) {
    target = 255;
  } else if (timeout && !stack[depth - 1]->keep_awake) {
    if (idle >= timeout) {
      target = 0;
      asleep = true;
    } else if (idle + 4000U >= timeout) {
      target = full / 3; /* a warning before it goes dark */
    }
  }
  if (asleep && settings.lock != LockOff) {
    ui_lock();
  }
  if (backlight == target) {
    return;
  }
  /* Brighten quickly, dim gently. */
  if (backlight < 0) { /* main() already lit the screen for the splash: no dip to black */
    backlight = target;
    light_backlight((uint8_t)backlight);
    return;
  }
  int diff = target - backlight;
  int step = diff > 0 ? diff / 3 + 1 : diff / 8 - 1;
  backlight += step;
  light_backlight((uint8_t)backlight);
}

/* ------------------------------------------------------------------ frame loop ---- */

static void handle(const InputEvent *e) {
  static bool swallow; /* the press that wakes the screen does nothing else */
  if (e->type == InputPress) {
    swallow = asleep;
  }
  last_input = systick_millis();
  asleep = false;
  if (swallow) {
    return;
  }
  if (e->type == InputPress) {
    pressed_here[e->button] = true;
  } else if (!pressed_here[e->button]) {
    return;
  }
  if (e->type == InputLong && e->button == ButtonBack && stack[depth - 1] != &TURN_OFF_SCREEN) {
    notify_haptic(30);
    nav_push(&TURN_OFF_SCREEN);
    return;
  }
  stack[depth - 1]->event(e);
}

void ui_press(Button b, bool hold) {
  asleep = false; /* a remote press acts at once instead of only waking the screen */
  handle(&(InputEvent){b, InputPress});
  handle(&(InputEvent){b, hold ? InputLong : InputShort});
}

void nav_frame(void) {
  static uint32_t next_frame, next_battery;

  InputEvent e;
  while (input_get(&e)) {
    handle(&e);
  }

  if (frame == 0 || (int32_t)(systick_millis() - next_battery) >= 0) {
    battery_read(&battery);
    battery_usb_power(); /* also makes sure it charges */
    next_battery = systick_millis() + 3000U;
  }

  canvas_clear();
  stack[depth - 1]->draw();
  canvas_clip(0, CANVAS_H);
  draw_toast();
  display_flush(compose());
  update_backlight();
  update_led();
  sys_watchdog_feed();
  frame++;

  /* Steady frame rate: sleep whatever is left. Slower in the dark, to save power. */
  uint32_t period = asleep && backlight == 0 ? FRAME_MS * 4U : FRAME_MS;
  int32_t left = (int32_t)(next_frame - systick_millis());
  if (left > 0 && left <= (int32_t)period) {
    delay_ms((uint32_t)left);
  }
  next_frame = systick_millis() + period;
}

/* ------------------------------------------------------------------ widgets ---- */

bool ui_step(const InputEvent *e, Button b) {
  return e->button == b && (e->type == InputPress || e->type == InputRepeat);
}

bool ui_tap(const InputEvent *e, Button b) {
  return e->button == b && e->type == InputShort;
}

void ui_header(const char *title, const char *right) {
  int room = CANVAS_W - 4;
  if (right) {
    bool fits = text_bold_width(title) + text_bold_width(right) + 8 <= room;
    int w = fits ? text_bold_width(right) : text_width(right);
    (fits ? text_bold : text_draw)(126 - w, 1, right, Black);
    room -= w + 5;
  }
  text_fit(2, 1, title, room, Black); /* a long name gets dots instead of running on */
  canvas_fill(0, 10, CANVAS_W, 1, Black);
}

static void hint(int x, const char *s) {
  int w = text_bold_width(s) + 6;
  canvas_round_fill(x, 53, w, 11, 1, Black);
  text_bold(x + 3, 55, s, White);
}

void ui_hint(const char *left, const char *center, const char *right) {
  if (left) {
    hint(0, left);
  }
  if (center) {
    hint((CANVAS_W - text_bold_width(center) - 6) / 2, center);
  }
  if (right) {
    hint(CANVAS_W - text_bold_width(right) - 6, right);
  }
}

void ui_bar(int x, int y, int w, int h, int value, int max) {
  canvas_round_frame(x, y, w, h, 1, Black);
  int fill = max > 0 ? (w - 4) * value / max : 0;
  canvas_fill(x + 2, y + 2, fill, h - 4, Black);
}

void ui_scrollbar(int y, int h, int index, int count) {
  if (count < 2) {
    return;
  }
  for (int i = 0; i < h; i += 3) {
    canvas_pixel(126, y + i, Black);
  }
  int thumb = h / count < 6 ? 6 : h / count;
  canvas_fill(125, y + (h - thumb) * index / (count - 1), 3, thumb, Black);
}

void list_reset(List *l, int count) {
  l->count = count;
  l->selected = 0;
  l->scroll_q8 = 0;
  l->cursor_q8 = 0;
}

void list_resize(List *l, int count) {
  l->count = count;
  if (l->selected >= count) {
    l->selected = count > 0 ? count - 1 : 0;
  }
}

bool list_event(List *l, const InputEvent *e) {
  int d = ui_step(e, ButtonDown) ? 1 : ui_step(e, ButtonUp) ? -1 : 0;
  if (d == 0 || l->count == 0) {
    return false;
  }
  int next = l->selected + d;
  if (next < 0 || next >= l->count) {
    if (e->type == InputRepeat) {
      return false; /* holding stops at the end; a fresh press wraps */
    }
    next = next < 0 ? l->count - 1 : 0;
  }
  l->selected = next;
  notify_haptic(8);
  return true;
}

static void glide(int *value, int target) {
  int diff = target - *value;
  *value += diff / 3;
  if (diff > -8 && diff < 8) {
    *value = target;
  }
}

void list_draw(List *l, int y, int row_h, int rows, void (*row)(int, int, bool)) {
  glide(&l->cursor_q8, l->selected * 256);
  int first = (l->scroll_q8 + 128) / 256;
  int top = l->selected < first ? l->selected
            : l->selected > first + rows - 1 ? l->selected - rows + 1
                                             : first;
  glide(&l->scroll_q8, top * 256);

  canvas_clip(y, y + rows * row_h);
  for (int i = 0; i < l->count; i++) {
    int ry = y + (i * 256 - l->scroll_q8) * row_h / 256;
    if (ry > y - row_h && ry < y + rows * row_h) {
      row(i, ry, i == l->selected);
    }
  }
  int cy = y + (l->cursor_q8 - l->scroll_q8) * row_h / 256;
  canvas_round_fill(0, cy, 123, row_h, 2, Invert);
  canvas_clip(0, CANVAS_H);
  ui_scrollbar(y, rows * row_h, l->selected, l->count);
}
