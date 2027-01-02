/* Infrared: learn a remote's buttons, save them by device, send them back.
 *
 * On the SD card a device is a folder and a button is a file in it:
 * BOKOS/IR/Living room TV/Power.bir. Buttons saved by earlier versions sit directly in
 * BOKOS/IR; they are listed as "Ungrouped" and can be moved into a device. */
#include "apps.h"
#include "ir.h"
#include "notify.h"
#include "storage.h"
#include "str.h"
#include <stddef.h>
#include <string.h>

#define DIR "BOKOS/IR"
#define MAX_SAVED 32
#define FILE_MAGIC 0x31524942U /* "BIR1" */
#define PATH_MAX (STORAGE_NAME_MAX * 2 + 16)

static StorageEntry found[MAX_SAVED * 2]; /* scratch for listing */
static StorageEntry devices[MAX_SAVED], buttons[MAX_SAVED];
static int device_count, button_count;
static bool ungrouped;     /* there are files directly in BOKOS/IR */
static char device[STORAGE_NAME_MAX + 1]; /* the open one; "" = ungrouped */
static List device_list, button_list;
static IrSignal heard;
static struct {
  uint32_t magic;
  IrSignal signal;
} blob;

/* BOKOS/IR[/folder][/name] */
static void path_for(char *out, const char *folder, const char *name) {
  out[0] = '\0';
  str_add(out, DIR);
  if (folder[0]) {
    str_add(out, "/");
    str_add(out, folder);
  }
  if (name[0]) {
    str_add(out, "/");
    str_add(out, name);
  }
}

static bool is_button(const StorageEntry *e) {
  size_t n = strlen(e->name);
  return !e->is_dir && !e->truncated && n > 4 && str_equal(&e->name[n - 4], ".bir");
}

static void sort(StorageEntry *e, int n) { /* by name, ignoring case */
  for (int i = 1; i < n; i++) {
    for (int j = i; j > 0 && str_order(e[j - 1].name, e[j].name) > 0; j--) {
      StorageEntry t = e[j];
      e[j] = e[j - 1];
      e[j - 1] = t;
    }
  }
}

static void load_devices(void) {
  int n = storage_list(DIR, found, MAX_SAVED * 2);
  device_count = 0;
  ungrouped = false;
  for (int i = 0; i < n; i++) {
    if (found[i].is_dir && !found[i].truncated && device_count < MAX_SAVED) {
      devices[device_count++] = found[i];
    }
    ungrouped = ungrouped || is_button(&found[i]);
  }
  sort(devices, device_count);
  list_resize(&device_list, 1 + device_count + (ungrouped ? 1 : 0));
}

static void load_buttons(void) {
  char path[PATH_MAX];
  path_for(path, device, "");
  int n = storage_list(path, found, MAX_SAVED * 2);
  button_count = 0;
  for (int i = 0; i < n && button_count < MAX_SAVED; i++) {
    if (is_button(&found[i])) {
      buttons[button_count] = found[i];
      buttons[button_count].name[strlen(found[i].name) - 4] = '\0'; /* shown without ".bir" */
      button_count++;
    }
  }
  sort(buttons, button_count);
  list_resize(&button_list, 1 + button_count);
}

static bool button_path(char *out, const char *folder, const char *button) {
  if (strlen(folder) + strlen(button) + 20 > PATH_MAX) {
    return false;
  }
  path_for(out, folder, button);
  str_add(out, ".bir");
  return true;
}

static void set_device(const char *name) {
  device[0] = '\0';
  str_add_n(device, name, STORAGE_NAME_MAX);
}

static const char *device_title(void) {
  return device[0] ? device : "Ungrouped";
}

static void send(const IrSignal *s) {
  bool sony = s->count < 45 && s->us[0] > 2000 && s->us[0] < 3000;
  ui_led(120, 0, 0, 200);
  notify_silence(); /* the service task can't run during a send, so don't leave a tone on */
  for (int i = 0; i < (sony ? 3 : 1); i++) { /* Sony devices expect three frames */
    ir_send(s);
  }
  notify_haptic(25);
}

static bool load(const char *button) {
  char path[PATH_MAX];
  if (!button_path(path, device, button)) {
    return false;
  }
  int got = storage_read(path, 0, &blob, sizeof blob);
  if (got < 8 || blob.magic != FILE_MAGIC || blob.signal.count == 0 ||
      blob.signal.count > IR_MAX_EDGES ||
      got < (int)(sizeof blob.magic + offsetof(IrSignal, us) + blob.signal.count * 2U)) {
    return false;
  }
  heard = blob.signal;
  return true;
}

/* ---- picking a name from a list of suggestions, or typing one ---- */

static const char *const DEVICE_IDEAS[] = {"TV", "Living room TV", "Bedroom TV", "Soundbar", "Air con",
                                           "Fan", "Lights", "Projector", "Streaming box"};
static const char *const BUTTON_IDEAS[] = {
    "Power", "Volume up", "Volume down", "Mute", "Channel up", "Channel down", "Input", "Home",
    "Menu", "Back", "OK", "Up", "Down", "Left", "Right", "Play", "Pause", "Stop", "Warmer",
    "Cooler", "Brighter", "Dimmer", "Speed"};
#define IDEAS(a) ((int)(sizeof a / sizeof a[0]))

typedef struct {
  List list;
  const char *title, *type;
  const StorageEntry *first; /* what already exists, listed before the ideas */
  int first_count;
  const char *const *ideas;
  int idea_count;
  void (*then)(const char *name);
} Pick;
/* Two, because choosing a button opens on top of choosing a device. */
static Pick picks[2];
static Pick *open_pick;

static bool exists(const StorageEntry *list, int n, const char *name) {
  for (int i = 0; i < n; i++) {
    if (str_order(list[i].name, name) == 0) {
      return true;
    }
  }
  return false;
}

/* Row 0 is "type a name". NULL past the end. */
static const char *pick_name(const Pick *p, int row) {
  row--;
  if (row < p->first_count) {
    return p->first[row].name;
  }
  row -= p->first_count;
  for (int i = 0; i < p->idea_count; i++) {
    if (!exists(p->first, p->first_count, p->ideas[i]) && row-- == 0) {
      return p->ideas[i];
    }
  }
  return NULL;
}

static void pick_row(int i, int y, bool selected) {
  (void)selected;
  text_fit(5, y + 2, i == 0 ? open_pick->type : pick_name(open_pick, i), 112, Black);
}

static void pick_draw(void) {
  ui_header(open_pick->title, NULL);
  list_draw(&open_pick->list, 12, 13, 4, pick_row);
}

static void pick_event(const InputEvent *e) {
  if (list_event(&open_pick->list, e)) {
    return;
  }
  if (ui_tap(e, ButtonOk)) {
    if (open_pick->list.selected == 0) {
      keyboard_open(open_pick->title, "", open_pick->then);
    } else {
      open_pick->then(pick_name(open_pick, open_pick->list.selected));
    }
  } else if (ui_tap(e, ButtonBack)) {
    notify_tune(TUNE_BACK);
    nav_pop();
  }
}

static void pick_device_enter(void) {
  open_pick = &picks[0];
}
static void pick_button_enter(void) {
  open_pick = &picks[1];
}
static const Screen PICK_DEVICE_SCREEN = {pick_device_enter, NULL, pick_draw, pick_event, false};
static const Screen PICK_BUTTON_SCREEN = {pick_button_enter, NULL, pick_draw, pick_event, false};

static void count_rows(Pick *p) {
  int rows = 1;
  while (pick_name(p, rows)) {
    rows++;
  }
  list_reset(&p->list, rows);
  p->list.selected = rows > 1 ? 1 : 0;
}

static void pick_device(const char *title, void (*then)(const char *)) {
  picks[0] = (Pick){.title = title, .type = "+ Type a name", .first = devices,
                    .first_count = device_count, .ideas = DEVICE_IDEAS,
                    .idea_count = IDEAS(DEVICE_IDEAS), .then = then};
  count_rows(&picks[0]);
  nav_push(&PICK_DEVICE_SCREEN);
}

static void pick_button(void (*then)(const char *)) {
  picks[1] = (Pick){.title = "Which button?", .type = "+ Type a name", .ideas = BUTTON_IDEAS,
                    .idea_count = IDEAS(BUTTON_IDEAS), .then = then};
  count_rows(&picks[1]);
  nav_push(&PICK_BUTTON_SCREEN);
}

/* ---- saving what was learned: device, then button ---- */

static int steps; /* screens to close once it's saved */
static bool for_device; /* learning from inside a device, so don't ask which */

static void close_steps(void) {
  while (steps > 0) {
    steps--;
    nav_pop();
  }
}

static void save_as(const char *button) {
  char path[PATH_MAX];
  path_for(path, device, "");
  blob.magic = FILE_MAGIC;
  blob.signal = heard;
  bool full = button_count >= MAX_SAVED;
  bool ok = !full && storage_mkdir("BOKOS") && storage_mkdir(DIR) && storage_mkdir(path) &&
            button_path(path, device, button) && storage_write(path, &blob, sizeof blob);
  notify_tune(ok ? TUNE_FOUND : TUNE_LOSE);
  ui_toast(ok ? "Saved" : full ? "This device is full" : "Needs an SD card");
  if (ok) {
    close_steps();
  }
}

static char button_name[KEYBOARD_MAX + 8];

/* "Power" again becomes "Power 2", so nothing is ever overwritten. */
static void button_picked(const char *name) {
  button_name[0] = '\0';
  str_add_n(button_name, name, KEYBOARD_MAX);
  for (int n = 2; n < 100 && exists(buttons, button_count, button_name); n++) {
    button_name[0] = '\0';
    str_add_n(button_name, name, KEYBOARD_MAX);
    str_add(button_name, " ");
    str_add_int(button_name, n);
  }
  save_as(button_name);
}

static void ask_button(void) {
  load_buttons();
  steps = for_device ? 2 : 3; /* Learn, maybe Which device, Which button */
  pick_button(button_picked);
}

static void device_picked(const char *name) {
  set_device(name);
  ask_button();
}

/* ---- learn ---- */

static bool captured;

static bool start_over;

static void learn_enter(void) {
  if (start_over) { /* but keep the signal when coming back from choosing a name */
    start_over = false;
    captured = false;
  }
  if (!captured) {
    ir_capture_start();
  }
}

static void learn_draw(void) {
  ui_header("Learn", NULL);
  if (!captured && ir_capture_take(&heard)) {
    captured = true;
    ir_capture_stop();
    notify_haptic(40);
    notify_tune(TUNE_FOUND);
    ui_led(0, 120, 0, 500);
  }
  if (!captured) {
    /* Waves arriving from a remote */
    for (int i = 0; i < 4; i++) {
      int x = 92 - (int)((ui_frame() * 2U + (uint32_t)i * 16U) % 64U);
      for (int thick = 0; thick < 2; thick++) {
        canvas_line(x + thick, 25, x - 4 + thick, 32, Black);
        canvas_line(x - 4 + thick, 32, x + thick, 39, Black);
      }
    }
    canvas_round_fill(8, 24, 14, 17, 2, Black);
    canvas_round_frame(100, 20, 14, 25, 2, Black);
    canvas_round_frame(99, 19, 16, 27, 2, Black);
    canvas_fill(104, 24, 6, 4, Black);
    for (int i = 0; i < 6; i++) {
      canvas_fill(104 + (i % 2) * 4, 31 + (i / 2) * 4, 2, 2, Black);
    }
    text_center(64, 54, "Press a remote key", Black);
    return;
  }
  char s[32];
  ir_describe(&heard, s);
  text_center(64, 14, s, Black);
  /* The real waveform, scaled to fit: high = light on */
  uint32_t total = 0, t = 0;
  for (int i = 0; i < heard.count; i++) {
    total += heard.us[i];
  }
  int x = 2;
  for (int i = 0; i < heard.count; i++) {
    t += heard.us[i];
    int next = 2 + (int)((uint64_t)t * 123U / total);
    int y = (i & 1) ? 46 : 27;
    canvas_line(x, y, next, y, Black);
    canvas_line(next, 27, next, 46, Black);
    x = next;
  }
  ui_hint("Retry", "Send", "Save");
}

static void learn_event(const InputEvent *e) {
  if (ui_tap(e, ButtonBack)) {
    notify_tune(TUNE_BACK);
    nav_pop();
  } else if (captured && ui_tap(e, ButtonLeft)) {
    start_over = true;
    learn_enter();
  } else if (captured && ui_tap(e, ButtonOk)) {
    send(&heard);
  } else if (captured && ui_tap(e, ButtonRight)) {
    if (for_device) {
      ask_button();
    } else {
      load_devices();
      pick_device("Which device?", device_picked);
    }
  }
}

static const Screen LEARN_SCREEN = {learn_enter, ir_capture_stop, learn_draw, learn_event, true};

static void learn(bool inside) {
  for_device = inside;
  start_over = true;
  nav_push(&LEARN_SCREEN);
}

/* ---- hold OK: rename, move or delete ---- */

typedef enum { Rename, Move, Remove } Action;
static List action_list;
static bool on_device; /* the menu is for a whole device rather than one button */
static char target[STORAGE_NAME_MAX + 1];
static bool sure;

static Action action_at(int row) {
  return on_device && row == 1 ? Remove : (Action)row;
}

static void report(bool ok, const char *done) {
  ui_toast(ok ? done : "That didn't work");
}

static void renamed(const char *name) {
  char from[PATH_MAX], to[PATH_MAX];
  if (on_device) {
    path_for(from, target, "");
    path_for(to, name, "");
    report(storage_rename(from, to), "Renamed");
  } else {
    report(button_path(from, device, target) && button_path(to, device, name) &&
               storage_rename(from, to),
           "Renamed");
  }
  nav_pop();
}

static void moved(const char *name) {
  char from[PATH_MAX], to[PATH_MAX];
  path_for(to, name, "");
  report(storage_mkdir(to) && button_path(from, device, target) && button_path(to, name, target) &&
             storage_rename(from, to),
         "Moved");
  nav_pop();
  nav_pop();
}

static bool delete_device(void) { /* its buttons first: only an empty folder can be deleted */
  char path[PATH_MAX];
  set_device(target);
  load_buttons();
  path_for(path, device, "");
  if (storage_list(path, found, MAX_SAVED * 2) != button_count) {
    return false; /* something in there isn't ours: leave all of it alone */
  }
  for (int i = 0; i < button_count; i++) {
    if (!button_path(path, device, buttons[i].name) || !storage_delete(path)) {
      return false;
    }
  }
  path_for(path, device, "");
  return storage_delete(path);
}

static void action_row(int i, int y, bool selected) {
  (void)selected;
  static const char *const NAME[] = {"Rename", "Move to a device", "Delete"};
  Action a = action_at(i);
  text_bold(5, y + 2, a == Remove && sure ? "Delete: press again" : NAME[a], Black);
}

static void action_draw(void) {
  ui_header(target, NULL);
  list_draw(&action_list, 12, 13, 4, action_row);
}

static void action_event(const InputEvent *e) {
  if (list_event(&action_list, e)) {
    sure = false;
    return;
  }
  if (ui_tap(e, ButtonBack)) {
    notify_tune(TUNE_BACK);
    nav_pop();
  } else if (ui_tap(e, ButtonOk)) {
    char path[PATH_MAX];
    switch (action_at(action_list.selected)) {
    case Rename:
      keyboard_open("New name", target, renamed);
      break;
    case Move:
      load_devices();
      pick_device("Move to", moved);
      break;
    case Remove:
      if (!sure) {
        sure = true;
        notify_haptic(30);
        break;
      }
      report(on_device ? delete_device() : button_path(path, device, target) && storage_delete(path),
             "Deleted");
      nav_pop();
    }
  }
}

static const Screen ACTION_SCREEN = {NULL, NULL, action_draw, action_event, false};

static void open_actions(const char *name, bool whole_device) {
  notify_haptic(30);
  target[0] = '\0';
  str_add_n(target, name, STORAGE_NAME_MAX);
  on_device = whole_device;
  sure = false;
  list_reset(&action_list, whole_device ? 2 : 3);
  nav_push(&ACTION_SCREEN);
}

static bool held_ok(const InputEvent *e) {
  return e->button == ButtonOk && e->type == InputLong;
}

/* ---- one device's buttons ---- */

static void button_row(int i, int y, bool selected) {
  (void)selected;
  text_fit(5, y + 2, i == 0 ? "+ Add a button" : buttons[i - 1].name, 112, Black);
}

static void device_draw(void) {
  ui_header(device_title(), button_list.selected ? "hold: edit" : NULL);
  list_draw(&button_list, 12, 13, 4, button_row);
}

static void device_event(const InputEvent *e) {
  if (list_event(&button_list, e)) {
    return;
  }
  int i = button_list.selected - 1;
  if (ui_tap(e, ButtonOk)) {
    if (i < 0) {
      learn(true);
    } else if (load(buttons[i].name)) {
      send(&heard);
      ui_toast("Sent");
    } else {
      ui_toast("Can't read that file");
    }
  } else if (held_ok(e) && i >= 0) {
    open_actions(buttons[i].name, false);
  } else if (ui_tap(e, ButtonBack)) {
    notify_tune(TUNE_BACK);
    nav_pop();
  }
}

static const Screen DEVICE_SCREEN = {load_buttons, NULL, device_draw, device_event, false};

/* ---- devices ---- */

static void ir_row(int i, int y, bool selected) {
  (void)selected;
  text_fit(5, y + 2, i == 0 ? "+ Learn a button" : i <= device_count ? devices[i - 1].name : "Ungrouped",
           112, Black);
}

static void ir_draw(void) {
  int i = device_list.selected;
  ui_header("Infrared", i >= 1 && i <= device_count ? "hold: edit" : NULL);
  list_draw(&device_list, 12, 13, 4, ir_row);
}

static void ir_event(const InputEvent *e) {
  if (list_event(&device_list, e)) {
    return;
  }
  int i = device_list.selected;
  if (ui_tap(e, ButtonOk)) {
    if (i == 0) {
      learn(false);
    } else {
      set_device(i <= device_count ? devices[i - 1].name : "");
      list_reset(&button_list, 0);
      nav_push(&DEVICE_SCREEN);
      button_list.selected = button_count > 0 ? 1 : 0; /* ready to send, not to learn */
    }
  } else if (held_ok(e) && i >= 1 && i <= device_count) {
    open_actions(devices[i - 1].name, true);
  } else if (ui_tap(e, ButtonBack)) {
    notify_tune(TUNE_BACK);
    nav_pop();
  }
}

const Screen IR_SCREEN = {load_devices, NULL, ir_draw, ir_event, false};
