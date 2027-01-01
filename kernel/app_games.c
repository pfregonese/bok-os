/* Bok Run (jump the fences) and Snake. Best scores are kept with the settings. */
#include "apps.h"
#include "notify.h"
#include "settings.h"
#include "str.h"
#include "systick.h"
#include <stddef.h>

static void game_over(const char *title, int score, int best, bool record) {
  canvas_round_fill(19, 13, 90, 40, 2, White);
  canvas_round_frame(20, 14, 88, 38, 2, Black);
  text_bold(64 - text_width(title) / 2 - 4, 18, title, Black);
  char s[32] = "";
  str_add_int(s, score);
  str_add(s, "   best ");
  str_add_int(s, best);
  text_center(64, 29, record && ui_frame() / 8U % 2U ? "New best!" : s, Black);
  text_center(64, 40, "OK: play again", Black);
}

/* ---- Bok Run ---- */

#define RUN_GROUND 56
#define FENCES 3

static int hen_y_q8, vel_q8; /* height above ground */
static int fence_x[FENCES], fence_h[FENCES];
static int distance_q8, speed_q8;
static bool run_over, run_record, started;

static void run_enter(void) {
  hen_y_q8 = vel_q8 = distance_q8 = 0;
  speed_q8 = 560;
  run_over = run_record = false;
  started = false;
  for (int i = 0; i < FENCES; i++) {
    fence_x[i] = 150 + i * 75;
    fence_h[i] = 9 + (int)random_below(6);
  }
}

static void run_step(void) {
  speed_q8 += 1;
  distance_q8 += speed_q8;
  static int carry;
  carry += speed_q8;
  int dx = carry / 256;
  carry %= 256;

  /* Holding the button jumps higher; letting go early cuts the jump short. */
  bool held = input_held(ButtonOk) || input_held(ButtonUp);
  if (hen_y_q8 > 0 || vel_q8 > 0) {
    hen_y_q8 += vel_q8;
    vel_q8 -= held && vel_q8 > 0 ? 62 : 110;
    if (hen_y_q8 <= 0) {
      hen_y_q8 = vel_q8 = 0;
    }
  }
  int furthest = 0;
  for (int i = 0; i < FENCES; i++) {
    furthest = fence_x[i] > furthest ? fence_x[i] : furthest;
  }
  for (int i = 0; i < FENCES; i++) {
    fence_x[i] -= dx;
    if (fence_x[i] < -6) {
      int gap = 62 + speed_q8 / 16 + (int)random_below(50);
      fence_x[i] = (furthest > 128 ? furthest : 128) + gap;
      furthest = fence_x[i];
      fence_h[i] = 9 + (int)random_below(7);
    }
    /* A little smaller than she looks, which feels fair. */
    if (fence_x[i] < 12 + 19 && fence_x[i] + 4 > 12 + 7 && hen_y_q8 / 256 < fence_h[i] - 2) {
      run_over = true;
      int score = distance_q8 / 256 / 10;
      run_record = score > settings.best_run;
      if (run_record) {
        settings.best_run = (uint16_t)score;
        settings_save();
      }
      notify_haptic(120);
      notify_tune(TUNE_LOSE);
      ui_led(120, 0, 0, 400);
    }
  }
  int before = (distance_q8 - speed_q8) / 2560 / 100, after = distance_q8 / 2560 / 100;
  if (after > before) {
    notify_tune(TUNE_SCORE);
  }
}

static void run_draw(void) {
  if (started && !run_over) {
    run_step();
  }
  int d = distance_q8 / 256;
  char s[16] = "";
  str_add_int(s, d / 10);
  text_right(126, 1, s, Black);
  /* Hills move slower than the ground */
  for (int x = 0; x < CANVAS_W; x++) {
    int h = wave((uint32_t)(x + d / 4) * 3U, 5) + wave((uint32_t)(x + d / 4) * 2U, 4);
    canvas_pixel(x, 40 - h, Black);
  }
  canvas_fill(0, RUN_GROUND, CANVAS_W, 1, Black);
  for (int x = 7 - d % 13; x < CANVAS_W; x += 13) {
    canvas_fill(x, RUN_GROUND + 3, 3, 1, Black);
    canvas_pixel(x + 6, RUN_GROUND + 5, Black);
  }
  for (int i = 0; i < FENCES; i++) {
    int x = fence_x[i], h = fence_h[i];
    canvas_fill(x, RUN_GROUND - h, 5, h, White);
    canvas_frame(x, RUN_GROUND - h, 2, h, Black);
    canvas_frame(x + 3, RUN_GROUND - h, 2, h, Black);
    canvas_fill(x - 1, RUN_GROUND - h + 3, 7, 1, Black);
    canvas_fill(x - 1, RUN_GROUND - h + 6, 7, 1, Black);
  }
  HenPose pose = {.step = started && !run_over ? d / 5 : -1,
                  .airborne = hen_y_q8 > 0,
                  .blink = run_over};
  hen_draw(8, RUN_GROUND - HEN_H - hen_y_q8 / 256, &pose);
  if (!started) {
    text_center(76, 14, "OK to jump", Black);
  }
  if (run_over) {
    game_over("Bok!", d / 10, settings.best_run, run_record);
  }
}

static void run_event(const InputEvent *e) {
  if (e->type == InputPress && (e->button == ButtonOk || e->button == ButtonUp)) {
    if (run_over) {
      if (e->button == ButtonOk) {
        run_enter();
      }
      return;
    }
    started = true;
    if (hen_y_q8 == 0) {
      vel_q8 = 900;
      notify_haptic(8);
    }
  } else if (ui_tap(e, ButtonBack)) {
    nav_pop();
  }
}

static const Screen RUN_SCREEN = {run_enter, NULL, run_draw, run_event, true};

/* ---- Snake ---- */

#define CELL 4
#define COLS 31
#define ROWS 12
#define SNAKE_X 2
#define SNAKE_Y 13

static unsigned char body_x[COLS * ROWS], body_y[COLS * ROWS]; /* ring buffer, head last */
static int head_at, length, grow;
static int dx, dy, next_dx, next_dy;
static int food_x, food_y;
static uint32_t next_move;
static bool snake_over, snake_record;

static bool on_snake(int x, int y, int skip_tail) {
  for (int i = 0; i < length - skip_tail; i++) {
    int k = (head_at - i + COLS * ROWS) % (COLS * ROWS);
    if (body_x[k] == x && body_y[k] == y) {
      return true;
    }
  }
  return false;
}

static void place_food(void) {
  do {
    food_x = (int)random_below(COLS);
    food_y = (int)random_below(ROWS);
  } while (on_snake(food_x, food_y, 0));
}

static void snake_enter(void) {
  length = 4;
  head_at = 3;
  for (int i = 0; i < 4; i++) {
    body_x[i] = (unsigned char)(8 + i);
    body_y[i] = ROWS / 2;
  }
  dx = next_dx = 1;
  dy = next_dy = 0;
  grow = 0;
  snake_over = snake_record = false;
  next_move = systick_millis() + 500U;
  place_food();
}

static void snake_step(void) {
  dx = next_dx;
  dy = next_dy;
  int x = body_x[head_at] + dx, y = body_y[head_at] + dy;
  if (x < 0 || x >= COLS || y < 0 || y >= ROWS || on_snake(x, y, grow ? 0 : 1)) {
    snake_over = true;
    snake_record = length - 4 > settings.best_snake;
    if (snake_record) {
      settings.best_snake = (uint16_t)(length - 4);
      settings_save();
    }
    notify_haptic(120);
    notify_tune(TUNE_LOSE);
    ui_led(120, 0, 0, 400);
    return;
  }
  head_at = (head_at + 1) % (COLS * ROWS);
  body_x[head_at] = (unsigned char)x;
  body_y[head_at] = (unsigned char)y;
  if (grow) {
    grow--;
    length++;
  }
  if (x == food_x && y == food_y) {
    grow++;
    notify_haptic(15);
    notify_tune(TUNE_SCORE);
    if (length + grow < COLS * ROWS) {
      place_food();
    }
  }
}

static void snake_draw(void) {
  if (!snake_over && (int32_t)(systick_millis() - next_move) >= 0) {
    snake_step();
    int ms = 150 - length * 2;
    next_move = systick_millis() + (uint32_t)(ms < 65 ? 65 : ms);
  }
  char s[16] = "";
  str_add_int(s, length - 4);
  text_bold(2, 1, "Snake", Black);
  text_right(126, 1, s, Black);
  canvas_frame(SNAKE_X - 2, SNAKE_Y - 2, COLS * CELL + 4, ROWS * CELL + 4, Black);
  for (int i = 0; i < length; i++) {
    int k = (head_at - i + COLS * ROWS) % (COLS * ROWS);
    int x = SNAKE_X + body_x[k] * CELL, y = SNAKE_Y + body_y[k] * CELL;
    canvas_fill(x, y, i ? 3 : 4, i ? 3 : 4, Black);
    if (i == 0) {
      canvas_pixel(x + 1, y + 1, White);
    }
  }
  int fx = SNAKE_X + food_x * CELL, fy = SNAKE_Y + food_y * CELL;
  if (ui_frame() / 6U % 4U) { /* a kernel of corn, twinkling */
    canvas_fill(fx + 1, fy, 2, 4, Black);
    canvas_fill(fx, fy + 1, 4, 2, Black);
  } else {
    canvas_fill(fx + 1, fy + 1, 2, 2, Black);
  }
  if (snake_over) {
    game_over("Game over", length - 4, settings.best_snake, snake_record);
  }
}

static void snake_event(const InputEvent *e) {
  if (ui_tap(e, ButtonBack)) {
    nav_pop();
    return;
  }
  if (e->type != InputPress) {
    return;
  }
  if (snake_over) {
    if (e->button == ButtonOk) {
      snake_enter();
    }
    return;
  }
  int nx = e->button == ButtonRight ? 1 : e->button == ButtonLeft ? -1 : 0;
  int ny = e->button == ButtonDown ? 1 : e->button == ButtonUp ? -1 : 0;
  if ((nx || ny) && !(nx == -dx && ny == -dy)) { /* no turning back on yourself */
    next_dx = nx;
    next_dy = ny;
  }
}

static const Screen SNAKE_SCREEN = {snake_enter, NULL, snake_draw, snake_event, true};

/* ---- picker ---- */

static List list = {.count = 2};

static void row(int i, int y, bool selected) {
  (void)selected;
  char s[16] = "best ";
  str_add_int(s, i ? settings.best_snake : settings.best_run);
  text_bold(6, y + 6, i ? "Snake" : "Bok Run", Black);
  text_right(117, y + 6, s, Black);
}

static void games_draw(void) {
  ui_header("Games", NULL);
  list_draw(&list, 14, 20, 2, row);
}

static void games_event(const InputEvent *e) {
  if (list_event(&list, e)) {
    return;
  }
  if (ui_tap(e, ButtonOk)) {
    notify_tune(TUNE_OK);
    nav_push(list.selected ? &SNAKE_SCREEN : &RUN_SCREEN);
  } else if (ui_tap(e, ButtonBack)) {
    notify_tune(TUNE_BACK);
    nav_pop();
  }
}

const Screen GAMES_SCREEN = {NULL, NULL, games_draw, games_event, false};
