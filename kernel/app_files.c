/* File browser with folders, and a viewer: text if it looks like text, hex otherwise. */
#include "apps.h"
#include "notify.h"
#include "storage.h"
#include "str.h"
#include <stddef.h>
#include <string.h>

#define MAX_ENTRIES 100
#define PATH_MAX 200

static char path[PATH_MAX]; /* "" is the root */
static StorageEntry entries[MAX_ENTRIES];
static int count;
static List list;

/* ---- viewer ---- */

#define VIEW_BYTES 8192
#define VIEW_ROWS 5
#define MAX_LINES 700

static uint8_t view[VIEW_BYTES];
static int view_len;
static uint32_t view_size;
static bool view_text;
static uint16_t lines[MAX_LINES];
static int line_count;
static int top;
static const char *view_name;

static void wrap_lines(void) {
  line_count = 0;
  int i = 0;
  while (i < view_len && line_count < MAX_LINES) {
    lines[line_count++] = (uint16_t)i;
    if (!view_text) {
      i += 6;
      continue;
    }
    int w = 0, last_space = -1, start = i;
    while (i < view_len && view[i] != '\n') {
      char c[2] = {(char)(view[i] < ' ' ? ' ' : view[i]), '\0'};
      w += text_width(c) + 1;
      if (w > 120) {
        if (last_space > start) {
          i = last_space + 1;
        }
        break;
      }
      if (c[0] == ' ') {
        last_space = i;
      }
      i++;
    }
    if (i < view_len && view[i] == '\n') {
      i++;
    }
  }
}

static void view_draw(void) {
  char s[40] = "";
  str_add_int(s, line_count ? (top + VIEW_ROWS >= line_count ? 100 : top * 100 / line_count) : 100);
  str_add(s, "%");
  canvas_clip(0, 10);
  text_fit(2, 1, view_name, 98, Black);
  canvas_clip(0, CANVAS_H);
  text_right(126, 1, s, Black);
  canvas_fill(0, 10, CANVAS_W, 1, Black);
  for (int r = 0; r < VIEW_ROWS && top + r < line_count; r++) {
    int from = lines[top + r];
    int to = top + r + 1 < line_count ? lines[top + r + 1] : view_len;
    int y = 13 + r * 10;
    if (view_text) {
      char line[130];
      int n = 0;
      for (int i = from; i < to && n < (int)sizeof line - 1; i++) {
        if (view[i] != '\n' && view[i] != '\r') {
          line[n++] = (char)(view[i] < ' ' ? ' ' : view[i]);
        }
      }
      line[n] = '\0';
      text_draw(2, y, line, Black);
    } else {
      for (int i = 0; i < 6 && from + i < view_len; i++) {
        char h[3] = "";
        uint8_t b = view[from + i];
        str_add_hex2(h, b);
        text_draw(2 + i * 14, y, h, Black);
        char c[2] = {(char)(b >= ' ' && b < 127 ? b : '.'), '\0'};
        text_draw(88 + i * 6, y, c, Black);
      }
    }
  }
  ui_scrollbar(13, 50, top, line_count - VIEW_ROWS + 1);
}

static void view_event(const InputEvent *e) {
  int max = line_count > VIEW_ROWS ? line_count - VIEW_ROWS : 0;
  int d = ui_step(e, ButtonDown)    ? 1
          : ui_step(e, ButtonUp)    ? -1
          : ui_step(e, ButtonRight) ? VIEW_ROWS
          : ui_step(e, ButtonLeft)  ? -VIEW_ROWS
                                    : 0;
  if (d) {
    top = top + d < 0 ? 0 : top + d > max ? max : top + d;
  } else if (ui_tap(e, ButtonBack)) {
    notify_tune(TUNE_BACK);
    nav_pop();
  }
}

static const Screen VIEW_SCREEN = {NULL, NULL, view_draw, view_event, true};

/* ---- browser ---- */

static void sort_entries(void) { /* folders first, then by name; insertion sort is plenty */
  for (int i = 1; i < count; i++) {
    StorageEntry e = entries[i];
    int j = i;
    while (j > 0) {
      const StorageEntry *p = &entries[j - 1];
      int order = (int)p->is_dir - (int)e.is_dir; /* >0: p stays ahead */
      for (int k = 0; order == 0; k++) {
        int a = p->name[k], b = e.name[k];
        a = a >= 'a' && a <= 'z' ? a - 32 : a;
        b = b >= 'a' && b <= 'z' ? b - 32 : b;
        order = b - a;
        if (a == 0 || b == 0) {
          order = order ? order : 1;
        }
      }
      if (order > 0) {
        break;
      }
      entries[j] = entries[j - 1];
      j--;
    }
    entries[j] = e;
  }
}

static void reload(void) {
  count = storage_list(path, entries, MAX_ENTRIES);
  if (count < 0) {
    count = 0;
  }
  sort_entries();
  list_resize(&list, count);
}

static void files_enter(void) {
  reload();
}

static void row(int i, int y, bool selected) {
  const StorageEntry *e = &entries[i];
  if (e->is_dir) {
    canvas_fill(4, y + 3, 4, 1, Black);
    canvas_frame(4, y + 4, 9, 6, Black);
  } else {
    canvas_frame(5, y + 2, 7, 9, Black);
    canvas_pixel(11, y + 2, White);
    canvas_fill(7, y + 5, 3, 1, Black);
    canvas_fill(7, y + 7, 3, 1, Black);
  }
  char s[16] = "";
  if (selected && !e->is_dir) {
    uint32_t kb = e->size / 1024U;
    str_add_int(s, (int)(e->size < 1024U ? e->size : kb < 10000U ? kb : kb / 1024U));
    str_add(s, e->size < 1024U ? "B" : kb < 10000U ? "K" : "M");
    text_right(119, y + 3, s, Black);
  }
  text_fit(17, y + 3, e->name, 102 - (s[0] ? text_bold_width(s) + 4 : 0), Black);
}

static void files_draw(void) {
  StorageState st = storage_state();
  static StorageState last;
  if (st != last) { /* card inserted or removed while we're open */
    last = st;
    path[0] = '\0';
    reload();
  }
  const char *slash = path;
  for (const char *p = path; *p; p++) {
    if (*p == '/') {
      slash = p + 1;
    }
  }
  ui_header(path[0] ? slash : "SD card", NULL);
  if (st != StorageReady || count == 0) {
    HenPose puzzled = {.step = -1, .blink = ui_frame() % 90U < 4U};
    hen_draw(4, 24, &puzzled);
    text_bold(42, 24, st == StorageNoCard ? "No SD card" : st == StorageUnreadable ? "Can't read it" : "Empty folder", Black);
    text_bold(42, 37, st == StorageNoCard       ? "Put one in"
                      : st == StorageUnreadable ? "Needs FAT32"
                                                : path[0] ? "Back: go up" : "Nothing yet", Black);
    return;
  }
  list_draw(&list, 12, 13, 4, row);
}

static void open_selected(void) {
  const StorageEntry *e = &entries[list.selected];
  if (e->truncated || strlen(path) + strlen(e->name) + 2 > PATH_MAX) {
    ui_toast("Name is too long");
    return;
  }
  size_t base = strlen(path);
  if (base) {
    str_add(path, "/");
  }
  str_add(path, e->name);
  if (e->is_dir) {
    list_reset(&list, 0);
    reload();
    return;
  }
  view_len = storage_read(path, 0, view, VIEW_BYTES);
  path[base] = '\0';
  if (view_len < 0) {
    ui_toast("Can't open that file");
    return;
  }
  view_size = e->size;
  view_name = e->name;
  view_text = true;
  for (int i = 0; i < view_len && i < 512; i++) {
    uint8_t c = view[i];
    if (c == 0 || (c < ' ' && c != '\n' && c != '\r' && c != '\t')) {
      view_text = false;
    }
  }
  wrap_lines();
  top = 0;
  nav_push(&VIEW_SCREEN);
  if (view_size > VIEW_BYTES) {
    ui_toast("Showing the first 8 KB");
  }
}

static void files_event(const InputEvent *e) {
  if (list_event(&list, e)) {
    return;
  }
  if ((ui_tap(e, ButtonOk) || ui_tap(e, ButtonRight)) && count > 0) {
    notify_haptic(12);
    open_selected();
  } else if (ui_tap(e, ButtonBack) || ui_tap(e, ButtonLeft)) {
    notify_tune(TUNE_BACK);
    if (!path[0]) {
      nav_pop();
      return;
    }
    char *cut = path;
    for (char *p = path; *p; p++) {
      if (*p == '/') {
        cut = p;
      }
    }
    *cut = '\0';
    list_reset(&list, 0);
    reload();
  }
}

const Screen FILES_SCREEN = {files_enter, NULL, files_draw, files_event, false};
