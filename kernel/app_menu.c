#include "apps.h"
#include "notify.h"
#include "settings.h"
#include <stddef.h>

SPRITE(ICON_RADIO, "......##......", "......##......", "..#...##...#..", ".#..#.##.#..#.",
       "#..#..##..#..#", "#..#..##..#..#", ".#..#.##.#..#.", "..#...##...#..", "......##......",
       ".....####.....", ".....#..#.....", "....##..##....", "....#....#....", "...########...");
SPRITE(ICON_IR, "..............", "#######.......", "#.....#...#...", "#.###.#.#..#..",
       "#.###.#..#.#..", "#.....#..#.#..", "#.#.#.#..#.#..", "#.....#..#.#..", "#.#.#.#.#..#..",
       "#.....#...#...", "#.#.#.#.......", "#.....#.......", "#######.......", "..............");
SPRITE(ICON_NFC, "..............", "#########.....", "#.......#..#..", "#.###...#...#.",
       "#.###...#.#..#", "#.......#..#.#", "#.......#..#.#", "#.......#..#.#", "#.......#.#..#",
       "#.#####.#...#.", "#.......#..#..", "#########.....", "..............", "..............");
SPRITE(ICON_FILES, "..............", ".#####........", "#.....#.......", "#......######.",
       "#............#", "#.############", "#.#..........#", "#.#..........#", "##..........#.",
       "##..........#.", "#..........#..", "############..", "..............", "..............");
SPRITE(ICON_CLOCK, "....######....", "..##......##..", ".#....#.....#.", ".#....#.....#.",
       "#.....#......#", "#.....#......#", "#.....####...#", "#............#", "#............#",
       "#............#", ".#..........#.", ".#..........#.", "..##......##..", "....######....");
SPRITE(ICON_GAMES, "..............", "..............", "..###....###..", ".#...####...#.",
       "#..#......#..#", "#.###....#.#.#", "#..#......#..#", "#............#", "#...######...#",
       "#..#......#..#", ".##........##.", "..............", "..............", "..............");
SPRITE(ICON_SETTINGS, "......##......", "..#..####..#..", ".############.", "..##########..",
       "..###....###..", ".###......###.", "####......####", "####......####", ".###......###.",
       "..###....###..", "..##########..", ".############.", "..#..####..#..", "......##......");
SPRITE(ICON_ABOUT, "....######....", "..##......##..", ".#....##....#.", ".#....##....#.",
       "#............#", "#....###.....#", "#.....##.....#", "#.....##.....#", "#.....##.....#",
       "#....####....#", ".#..........#.", ".#..........#.", "..##......##..", "....######....");

/* The gear a sixteenth of a turn on: alternating the two makes it spin. */
SPRITE(ICON_SETTINGS_2, "....##..##....", "...####.##....", ".##########.#.", ".###########..",
       ".###......###.", "####......###.", ".##........###", "###........##.", ".###......####",
       ".###......###.", "..###########.", ".#.##########.", "....##.####...", "....##..##....");

/* What the selected icon does, drawn over its sprite. t counts frames since it was chosen. */
static void waves(int x, int y, int from, int first, uint32_t t) { /* signal spreading right */
  uint32_t k = t / 7U % 4U;
  if (k == 0) {
    canvas_fill(x + from, y, 14 - from, 14, White);
  } else if (k == 1) {
    canvas_fill(x + from + first, y, 14 - from - first, 14, White);
  }
}

static void animate_radio(int x, int y, uint32_t t) {
  uint32_t k = t / 7U % 4U;
  int hide = k == 0 ? 5 : k == 1 ? 3 : 0;
  canvas_fill(x, y, hide, 9, White);
  canvas_fill(x + 14 - hide, y, hide, 9, White);
}
static void animate_ir(int x, int y, uint32_t t) {
  waves(x, y, 8, 2, t);
}
static void animate_nfc(int x, int y, uint32_t t) {
  waves(x, y, 9, 2, t);
}
static void animate_files(int x, int y, uint32_t t) { /* a sheet slides in and out */
  int up = 3 + wave(t * 5U, 3);
  canvas_fill(x + 4, y + 5 - up, 7, up, White);
  canvas_frame(x + 4, y + 5 - up, 7, up + 1, Black);
}
static void animate_clock(int x, int y, uint32_t t) {
  static const signed char HAND[8][2] = {{0, -4}, {3, -3}, {4, 0}, {3, 3}, {0, 4}, {-3, 3}, {-4, 0}, {-3, -3}};
  const signed char *m = HAND[t / 5U % 8U], *h = HAND[t / 40U % 8U];
  canvas_fill(x + 2, y + 2, 10, 10, White);
  canvas_line(x + 6, y + 6, x + 6 + m[0], y + 6 + m[1], Black);
  canvas_line(x + 6, y + 6, x + 6 + h[0] / 2, y + 6 + h[1] / 2, Black);
}
static void animate_games(int x, int y, uint32_t t) { /* buttons being mashed */
  canvas_fill(x + 9, y + 4, 4, 3, White);
  canvas_fill(t / 6U % 2U ? x + 9 : x + 11, y + 4, 2, 2, Black);
  if (t / 9U % 2U) {
    canvas_fill(x + 2, y + 4, 3, 3, Black);
  }
}
static void animate_settings(int x, int y, uint32_t t) {
  if (t / 5U % 2U) {
    canvas_fill(x, y, 14, 14, White);
    canvas_sprite(x, y, &ICON_SETTINGS_2, false);
  }
}
static void animate_about(int x, int y, uint32_t t) { /* the dot on the i jumps */
  int up = (int)(t % 24U) < 12 ? wave(t % 24U * 10U, 2) : 0;
  canvas_fill(x + 6, y + 2, 2, 2, White);
  canvas_fill(x + 6, y + 2 - up, 2, 2, Black);
}

static const struct {
  const char *label;
  const Sprite *icon;
  const Screen *screen;
  void (*animate)(int x, int y, uint32_t t);
} ITEMS[] = {
    {"Sub-GHz", &ICON_RADIO, &SUBGHZ_SCREEN, animate_radio}, {"Infrared", &ICON_IR, &IR_SCREEN, animate_ir},
    {"NFC", &ICON_NFC, &NFC_SCREEN, animate_nfc},          {"Files", &ICON_FILES, &FILES_SCREEN, animate_files},
    {"Clock", &ICON_CLOCK, &CLOCK_SCREEN, animate_clock},    {"Games", &ICON_GAMES, &GAMES_SCREEN, animate_games},
    {"Settings", &ICON_SETTINGS, &SETTINGS_SCREEN, animate_settings}, {"About", &ICON_ABOUT, &ABOUT_SCREEN, animate_about},
};
#define ITEM_COUNT ((int)(sizeof ITEMS / sizeof ITEMS[0]))

static List list = {.count = ITEM_COUNT};
static uint32_t moved_at;

static void menu_row(int i, int y, bool selected) {
  int hop = 0;
  if (selected) { /* the icon hops once when it is chosen */
    uint32_t t = ui_frame() - moved_at;
    hop = t < 10U ? wave(t * 12U, 3) : 0;
  }
  canvas_sprite(5, y + 4 - hop, ITEMS[i].icon, false);
  if (selected && !settings.calm && ui_frame() - moved_at >= 10U) {
    ITEMS[i].animate(5, y + 4, ui_frame() - moved_at - 10U);
  }
  text_bold(selected ? 27 : 25, y + 7, ITEMS[i].label, Black);
}

static void menu_draw(void) {
  list_draw(&list, 0, 21, 3, menu_row);
}

static void menu_event(const InputEvent *e) {
  if (list_event(&list, e)) {
    moved_at = ui_frame();
  } else if (ui_step(e, ButtonOk) && e->type == InputPress) {
    notify_haptic(15);
    notify_tune(TUNE_OK);
    nav_push(ITEMS[list.selected].screen);
  } else if (ui_tap(e, ButtonBack)) {
    notify_tune(TUNE_BACK);
    nav_pop();
  }
}

const Screen MENU_SCREEN = {NULL, NULL, menu_draw, menu_event, false};
