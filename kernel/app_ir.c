/* Infrared: learn a button from a remote, save it to the SD card, send it back. */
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

static StorageEntry saved[MAX_SAVED];
static int saved_count;
static List list;
static IrSignal heard;
static struct {
  uint32_t magic;
  IrSignal signal;
} blob;

static void path_for(char *out, const char *name) {
  out[0] = '\0';
  str_add(out, DIR "/");
  str_add(out, name);
}

static void reload(void) {
  saved_count = storage_list(DIR, saved, MAX_SAVED);
  if (saved_count < 0) {
    saved_count = 0;
  }
  list_resize(&list, saved_count + 1);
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

static bool load(const char *name) {
  char path[STORAGE_NAME_MAX + 16];
  path_for(path, name);
  int got = storage_read(path, 0, &blob, sizeof blob);
  if (got < 8 || blob.magic != FILE_MAGIC || blob.signal.count == 0 ||
      blob.signal.count > IR_MAX_EDGES ||
      got < (int)(sizeof blob.magic + offsetof(IrSignal, us) + blob.signal.count * 2U)) {
    return false;
  }
  heard = blob.signal;
  return true;
}

static void save(void) {
  char name[20], path[STORAGE_NAME_MAX + 16];
  for (int n = 1; n < 100; n++) { /* first unused number */
    name[0] = '\0';
    str_add(name, "Button ");
    str_add_02(name, n);
    str_add(name, ".bir");
    bool used = false;
    for (int i = 0; i < saved_count; i++) {
      used = used || (strlen(saved[i].name) == strlen(name) &&
                      memcmp(saved[i].name, name, strlen(name)) == 0);
    }
    if (!used) {
      break;
    }
  }
  path_for(path, name);
  blob.magic = FILE_MAGIC;
  blob.signal = heard;
  bool ok = saved_count < MAX_SAVED && storage_mkdir("BOKOS") && storage_mkdir(DIR) &&
            storage_write(path, &blob, sizeof blob);
  notify_tune(ok ? TUNE_FOUND : TUNE_LOSE);
  ui_toast(ok ? "Saved" : saved_count >= MAX_SAVED ? "List is full" : "Needs an SD card");
}

/* ---- learn ---- */

static bool captured;

static void learn_enter(void) {
  captured = false;
  ir_capture_start();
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
    learn_enter();
  } else if (captured && ui_tap(e, ButtonOk)) {
    send(&heard);
  } else if (captured && ui_tap(e, ButtonRight)) {
    save();
    nav_pop();
  }
}

static const Screen LEARN_SCREEN = {learn_enter, ir_capture_stop, learn_draw, learn_event, true};

/* A saved button's name, without ".bir". */
static void label(char *out, int i) {
  int len = (int)strlen(saved[i].name);
  out[0] = '\0';
  str_add_n(out, saved[i].name, len > 4 ? len - 4 : len);
}

/* ---- delete confirmation ---- */

static void delete_draw(void) {
  char s[STORAGE_NAME_MAX + 1];
  label(s, list.selected - 1);
  ui_header("Delete?", NULL);
  text_center(64, 28, s, Black);
  ui_hint("Cancel", NULL, "Delete");
}

static void delete_event(const InputEvent *e) {
  if (ui_tap(e, ButtonRight)) {
    char path[STORAGE_NAME_MAX + 16];
    path_for(path, saved[list.selected - 1].name);
    ui_toast(storage_delete(path) ? "Deleted" : "Couldn't delete");
    nav_pop();
  } else if (ui_tap(e, ButtonLeft) || ui_tap(e, ButtonBack)) {
    nav_pop();
  }
}

static const Screen DELETE_SCREEN = {NULL, NULL, delete_draw, delete_event, false};

/* ---- list ---- */

static void ir_row(int i, int y, bool selected) {
  (void)selected;
  if (i == 0) {
    text_bold(5, y + 2, "+ Learn a button", Black);
    return;
  }
  char s[STORAGE_NAME_MAX + 1];
  label(s, i - 1);
  text_fit(5, y + 2, s, 112, Black);
}

static void ir_draw(void) {
  ui_header("Infrared", list.selected ? "hold: del" : NULL);
  list_draw(&list, 12, 13, 4, ir_row);
}

static void ir_event(const InputEvent *e) {
  if (list_event(&list, e)) {
    return;
  }
  if (ui_tap(e, ButtonOk)) {
    if (list.selected == 0) {
      nav_push(&LEARN_SCREEN);
    } else if (load(saved[list.selected - 1].name)) {
      send(&heard);
      ui_toast("Sent");
    } else {
      ui_toast("Can't read that file");
    }
  } else if (e->button == ButtonOk && e->type == InputLong && list.selected > 0) {
    notify_haptic(30);
    nav_push(&DELETE_SCREEN);
  } else if (ui_tap(e, ButtonBack)) {
    notify_tune(TUNE_BACK);
    nav_pop();
  }
}

const Screen IR_SCREEN = {reload, NULL, ir_draw, ir_event, false};
