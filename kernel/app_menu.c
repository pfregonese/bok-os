#include "apps.h"
#include "notify.h"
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

static const struct {
  const char *label;
  const Sprite *icon;
  const Screen *screen;
} ITEMS[] = {
    {"Sub-GHz", &ICON_RADIO, &SUBGHZ_SCREEN}, {"Infrared", &ICON_IR, &IR_SCREEN},
    {"NFC", &ICON_NFC, &NFC_SCREEN},          {"Files", &ICON_FILES, &FILES_SCREEN},
    {"Clock", &ICON_CLOCK, &CLOCK_SCREEN},    {"Games", &ICON_GAMES, &GAMES_SCREEN},
    {"Settings", &ICON_SETTINGS, &SETTINGS_SCREEN}, {"About", &ICON_ABOUT, &ABOUT_SCREEN},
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
  if (selected) {
    text_bold(27, y + 7, ITEMS[i].label, Black);
  } else {
    text_draw(25, y + 7, ITEMS[i].label, Black);
  }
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
