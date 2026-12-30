#include "gui.h"
#include "display.h"
#include "font.h"

#define TITLE_BAR_H 12
#define ROW_H 17
#define VISIBLE_ROWS 3
/* +1, not flush against the title bar -- without this gap, selecting the very first
 * row (a real, easy-to-hit case) fills solid black immediately below an already-solid-
 * black title bar with no visible seam between them, reading as one oversized header
 * rather than "title bar + a highlighted row" (caught by rendering real screens through
 * a host-side simulator, see scratchpad notes -- not something spotted from code alone). */
#define LIST_Y (TITLE_BAR_H + 1)

void menu_init(Menu *menu, const char *title, const MenuItem *items, int count) {
  menu->title = title;
  menu->items = items;
  menu->count = count;
  menu->selected = 0;
  menu->scroll_offset = 0;
}

void menu_move(Menu *menu, int delta) {
  int next = menu->selected + delta;
  if (next < 0) {
    next = 0;
  }
  if (next > menu->count - 1) {
    next = menu->count - 1;
  }
  menu->selected = next;
}

static void draw_row(int row_y, const MenuItem *item, bool selected) {
  if (selected) {
    display_fill_rect(0, row_y, DISPLAY_WIDTH, ROW_H, true);
  }
  bool ink = !selected;

  int text_x = 3;
  if (item->icon) {
    icon_draw(3, row_y + (ROW_H - ICON_SIZE) / 2, item->icon, 1, ink);
    text_x = 3 + ICON_SIZE + 3;
  }
  font_draw_text_ex(text_x, row_y + (ROW_H - FONT_HEIGHT) / 2, item->label, 1, ink);
}

void menu_draw(Menu *menu) {
  /* Keep the selected row on-screen -- the only state menu_draw() ever changes besides
   * the framebuffer itself. */
  if (menu->selected < menu->scroll_offset) {
    menu->scroll_offset = menu->selected;
  }
  if (menu->selected >= menu->scroll_offset + VISIBLE_ROWS) {
    menu->scroll_offset = menu->selected - VISIBLE_ROWS + 1;
  }

  display_clear();

  display_fill_rect(0, 0, DISPLAY_WIDTH, TITLE_BAR_H, true);
  font_draw_text_ex(3, (TITLE_BAR_H - FONT_HEIGHT) / 2, menu->title, 1, false);

  int visible = menu->count - menu->scroll_offset;
  if (visible > VISIBLE_ROWS) {
    visible = VISIBLE_ROWS;
  }
  for (int i = 0; i < visible; i++) {
    int index = menu->scroll_offset + i;
    draw_row(LIST_Y + i * ROW_H, &menu->items[index], index == menu->selected);
  }

  if (menu->count > VISIBLE_ROWS) {
    int track_h = ROW_H * VISIBLE_ROWS;
    int thumb_h = track_h * VISIBLE_ROWS / menu->count;
    if (thumb_h < 6) {
      thumb_h = 6;
    }
    int scroll_range = menu->count - VISIBLE_ROWS;
    int thumb_y = LIST_Y + (track_h - thumb_h) * menu->scroll_offset / scroll_range;
    display_fill_rect(DISPLAY_WIDTH - 2, thumb_y, 2, thumb_h, true);
  }

  display_flush();
}
