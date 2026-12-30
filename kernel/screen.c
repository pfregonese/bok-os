#include "screen.h"
#include <stddef.h>

#define SCREEN_STACK_DEPTH 8

static const Screen *stack[SCREEN_STACK_DEPTH];
static int depth = 0;
static bool was_pressed[ButtonCount];

void screen_push(const Screen *screen) {
  if (depth >= SCREEN_STACK_DEPTH) {
    return; /* shouldn't happen -- the GUI's nesting is shallow by design -- but a
               silently-ignored push beats corrupting the stack array. */
  }
  stack[depth++] = screen;
  if (screen->on_enter) {
    screen->on_enter();
  }
}

void screen_pop(void) {
  if (depth <= 1) {
    return;
  }
  depth--;
  if (stack[depth - 1]->on_enter) {
    stack[depth - 1]->on_enter();
  }
}

void screen_run_once(void) {
  if (depth == 0) {
    return;
  }
  const Screen *current = stack[depth - 1];

  for (int i = 0; i < ButtonCount; i++) {
    bool pressed = button_pressed((Button)i);
    if (pressed && !was_pressed[i]) {
      current->on_button((Button)i);
      /* `current` may now be stale (on_button() can have pushed/popped) -- re-fetch
       * before render() below, and don't dispatch a second button this same frame
       * against a screen that just changed underneath it. */
      was_pressed[i] = pressed;
      break;
    }
    was_pressed[i] = pressed;
  }

  stack[depth - 1]->render();
}
