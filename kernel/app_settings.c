#include "apps.h"
#include "display.h"
#include "notify.h"
#include "settings.h"
#include "storage.h"
#include "str.h"
#include "sys.h"
#include "systick.h"
#include <stddef.h>

#ifndef BOKOS_VERSION
#define BOKOS_VERSION "dev"
#endif

/* ---- flashlight ---- */

static void torch_enter(void) {
  ui_force_bright(true);
}
static void torch_leave(void) {
  ui_force_bright(false);
}
static void torch_draw(void) { /* a blank LCD lets the most backlight through */
}
static void torch_event(const InputEvent *e) {
  if (ui_tap(e, ButtonBack) || ui_tap(e, ButtonOk)) {
    nav_pop();
  }
}
static const Screen TORCH_SCREEN = {torch_enter, torch_leave, torch_draw, torch_event, true};

/* ---- update mode ---- */

static void update_draw(void) {
  ui_header("Update mode", NULL);
  text_center(64, 17, "Restarts, ready for", Black);
  text_center(64, 28, "an update by USB.", Black);
  text_center(64, 39, "The screen is blank.", Black);
  ui_hint("Cancel", NULL, "Continue");
}
static void update_event(const InputEvent *e) {
  if (ui_tap(e, ButtonRight)) {
    sys_enter_update_mode();
  } else if (ui_tap(e, ButtonBack) || ui_tap(e, ButtonLeft)) {
    nav_pop();
  }
}
static const Screen UPDATE_SCREEN = {NULL, NULL, update_draw, update_event, false};

/* ---- turn off: from Settings, or by holding Back anywhere ---- */

static void turn_off_draw(void) {
  bool usb = battery_usb_power() == UsbPresent;
  text_bold(36, 3, "Turn off?", Black);
  HenPose asleep = {.step = -1, .asleep = true};
  hen_draw(8, 15, &asleep);
  text_bold(48, 22, usb ? "Unplug USB" : "To turn on,", Black);
  text_bold(48, 33, usb ? "first" : "hold Back", Black);
  ui_hint("Home", NULL, usb ? NULL : "Turn off");
}

static void turn_off_now(void) {
  notify_silence();
  canvas_clear();
  text_big(64 - text_width("Bye!"), 24, "Bye!", 2, Black);
  display_flush(canvas_buffer());
  delay_ms(900);
  /* A button still held down would turn it straight back on. */
  for (int i = 0; i < 50; i++) {
    bool held = false;
    for (int b = 0; b < ButtonCount; b++) {
      held = held || input_held((Button)b);
    }
    if (!held) {
      break;
    }
    delay_ms(100);
  }
  battery_disconnect();
  delay_ms(1000);
  ui_toast("Couldn't turn off");
}

static void turn_off_event(const InputEvent *e) {
  if (ui_tap(e, ButtonRight) || ui_tap(e, ButtonOk)) {
    if (battery_usb_power() == UsbPresent) {
      ui_toast("Unplug USB first");
    } else {
      turn_off_now();
    }
  } else if (ui_tap(e, ButtonLeft)) {
    nav_home();
  } else if (ui_tap(e, ButtonBack)) {
    nav_pop();
  }
}

const Screen TURN_OFF_SCREEN = {NULL, NULL, turn_off_draw, turn_off_event, false};

/* ---- lock: off, simple or PIN ---- */

static List lock_list = {.count = LOCK_MODES};

static void lock_choice_enter(void) {
  lock_list.selected = settings.lock;
}

static void lock_choice_row(int i, int y, bool selected) {
  (void)selected;
  static const char *const NAME[LOCK_MODES] = {"Off", "Simple", "PIN"};
  static const char *const HOW[LOCK_MODES] = {"", "Back 3 times", "arrow keys"};
  if (i == settings.lock) {
    canvas_round_fill(5, y + 4, 5, 5, 1, Black);
  } else {
    canvas_round_frame(5, y + 4, 5, 5, 1, Black);
  }
  text_pair(15, 117, y + 3, NAME[i], HOW[i], Black);
}

static void lock_choice_draw(void) {
  ui_header("Lock", NULL);
  list_draw(&lock_list, 12, 13, 3, lock_choice_row);
  text_center(64, 54, "Hold Up: lock now", Black);
}

static void lock_choice_event(const InputEvent *e) {
  if (list_event(&lock_list, e)) {
    return;
  }
  if (ui_tap(e, ButtonOk)) {
    if (lock_list.selected == LockPin) {
      nav_push(&SET_PIN_SCREEN); /* also how to change it */
      return;
    }
    settings.lock = (uint8_t)lock_list.selected;
    settings_save();
    notify_haptic(15);
    nav_pop();
  } else if (ui_tap(e, ButtonBack)) {
    notify_tune(TUNE_BACK);
    nav_pop();
  }
}

static const Screen LOCK_CHOICE_SCREEN = {lock_choice_enter, NULL, lock_choice_draw, lock_choice_event, false};

/* ---- list ---- */

typedef enum {
  Brightness,
  Contrast,
  Timeout,
  Haptics,
  Volume,
  Led,
  Animations,
  Lock,
  SetTime,
  Torch,
  UpdateMode,
  Restart,
  TurnOff,
  SettingCount
} Setting;

static const char *const LABELS[SettingCount] = {"Brightness", "Contrast", "Screen off", "Vibration",
                                                 "Sound",      "LED", "Animations", "Lock", "Set time",   "Flashlight",
                                                 "Update mode", "Restart",  "Turn off"};
static List list = {.count = SettingCount};
static bool dirty;

static void settings_enter(void) {
  dirty = false;
}

static void settings_leave(void) {
  if (dirty) {
    settings_save();
    dirty = false;
  }
}

static void row(int i, int y, bool selected) {
  (void)selected;
  const char *value = ">";
  char s[12] = "";
  switch ((Setting)i) {
  case Brightness:
  case Contrast:
  case Volume:
    text_bold(5, y + 3, LABELS[i], Black);
    if (i == Volume && settings.volume == 0) {
      value = "Off";
      break;
    }
    ui_bar(77, y + 3, 40, 7, i == Brightness ? settings.brightness : i == Contrast ? settings.contrast - 20 : settings.volume,
           i == Brightness ? 10 : i == Contrast ? 24 : 4);
    return;
  case Timeout: {
    int t = SETTINGS_TIMEOUTS[settings.timeout];
    if (t == 0) {
      str_add(s, "Never");
    } else {
      str_add_int(s, t < 60 ? t : t / 60);
      str_add(s, t < 60 ? " sec" : " min");
    }
    value = s;
    break;
  }
  case Haptics:
    value = settings.haptics ? "On" : "Off";
    break;
  case Led:
    value = settings.led ? "On" : "Off";
    break;
  case Animations:
    value = settings.calm ? "Less" : "Full";
    break;
  case Lock:
    value = settings.lock == LockPin ? "PIN" : settings.lock == LockSimple ? "Simple" : "Off";
    break;
  default:
    break;
  }
  text_pair(5, 117, y + 3, LABELS[i], value, Black);
}

static void settings_draw(void) {
  ui_header("Settings", NULL);
  list_draw(&list, 12, 13, 4, row);
}

static uint8_t step(uint8_t v, int d, int lo, int hi) {
  int n = v + d;
  return (uint8_t)(n < lo ? lo : n > hi ? hi : n);
}

static void adjust(Setting s, int d) {
  switch (s) {
  case Brightness:
    settings.brightness = step(settings.brightness, d, 0, 10);
    break;
  case Contrast:
    settings.contrast = step(settings.contrast, d * 2, 20, 44);
    break;
  case Timeout:
    settings.timeout = step(settings.timeout, d, 0, SETTINGS_TIMEOUT_COUNT - 1);
    break;
  case Haptics:
    settings.haptics = !settings.haptics;
    break;
  case Animations:
    settings.calm = !settings.calm;
    break;
  case Volume:
    settings.volume = step(settings.volume, d, 0, 4);
    break;
  case Led:
    settings.led = !settings.led;
    ui_led(0, 0, 120, 400);
    break;
  default:
    return;
  }
  dirty = true;
  settings_apply();
  notify_haptic(10);
  if (s == Volume) {
    notify_tune(TUNE_SCORE);
  }
}

static void settings_event(const InputEvent *e) {
  if (list_event(&list, e)) {
    return;
  }
  Setting s = (Setting)list.selected;
  if (ui_step(e, ButtonRight) || ui_step(e, ButtonLeft)) {
    bool toggle = s == Haptics || s == Led || s == Animations;
    if (!toggle || e->type == InputPress) {
      adjust(s, e->button == ButtonRight ? 1 : -1);
    }
  } else if (ui_tap(e, ButtonOk)) {
    switch (s) {
    case Lock:
      nav_push(&LOCK_CHOICE_SCREEN);
      break;
    case Haptics:
    case Led:
    case Animations:
      adjust(s, 1);
      break;
    case SetTime:
      nav_push(&SET_TIME_SCREEN);
      break;
    case Torch:
      nav_push(&TORCH_SCREEN);
      break;
    case UpdateMode:
      nav_push(&UPDATE_SCREEN);
      break;
    case Restart:
      settings_leave();
      sys_restart();
    case TurnOff:
      nav_push(&TURN_OFF_SCREEN);
      break;
    default:
      break;
    }
  } else if (ui_tap(e, ButtonBack)) {
    notify_tune(TUNE_BACK);
    nav_pop();
  }
}

const Screen SETTINGS_SCREEN = {settings_enter, settings_leave, settings_draw, settings_event, false};

/* ---- about ---- */

#define ABOUT_ROWS 8
static List about = {.count = ABOUT_ROWS};

static void about_row(int i, int y, bool selected) {
  (void)selected;
  static const char *const NAME[ABOUT_ROWS] = {"Version", "Battery", "Voltage", "Current",
                                               "Temperature", "Battery life", "Uptime", "Hen"};
  const BatteryInfo *b = ui_battery();
  char s[32] = "";
  if (i >= 1 && i <= 5 && !b->valid) {
    str_add(s, "unknown");
  } else {
    switch (i) {
    case 0:
      str_add(s, BOKOS_VERSION);
      break;
    case 1:
      str_add_int(s, b->percent);
      str_add(s, "%");
      break;
    case 2:
      str_add_int(s, b->millivolts);
      str_add(s, " mV");
      break;
    case 3:
      str_add_int(s, b->milliamps);
      str_add(s, " mA");
      break;
    case 4:
      str_add_int(s, b->temp_c);
      str_add(s, " C");
      break;
    case 5:
      str_add_int(s, b->health);
      str_add(s, "%");
      break;
    case 7:
      str_add(s, "level ");
      str_add_int(s, hen_level());
      str_add(s, ", ");
      str_add(s, hen_rank(hen_level()));
      break;
    default: {
      uint32_t t = systick_millis() / 1000U;
      str_add_int(s, (int)(t / 3600U));
      str_add(s, ":");
      str_add_02(s, (int)(t / 60U % 60U));
      str_add(s, ":");
      str_add_02(s, (int)(t % 60U));
    }
    }
  }
  text_pair(5, 118, y + 3, i == 1 && b->valid && b->milliamps > 10 ? "Charging" : NAME[i], s, Black);
}

static void about_draw(void) {
  ui_header("Bok OS", "pfregonese");
  list_draw(&about, 12, 13, 4, about_row);
}

static void about_event(const InputEvent *e) {
  if (!list_event(&about, e) && ui_tap(e, ButtonBack)) {
    notify_tune(TUNE_BACK);
    nav_pop();
  }
}

const Screen ABOUT_SCREEN = {NULL, NULL, about_draw, about_event, false};
