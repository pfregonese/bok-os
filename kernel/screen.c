#include "screen.h"
#include "display.h"
#include "systick.h"
#include <stddef.h>

#define SCREEN_STACK_DEPTH 8

static const Screen *stack[SCREEN_STACK_DEPTH];
static int depth = 0;
static bool was_pressed[ButtonCount];

/* A quick left-to-right wipe-to-black over whatever's currently on screen -- covers the
 * outgoing screen's last frame before the incoming one's on_enter()/render() replace it,
 * so navigation reads as an intentional transition rather than an instant, jarring cut.
 * Runs over the framebuffer's existing content (no display_clear() first) since that
 * content is exactly what should be covered. ~70ms total -- quick enough that it reads
 * as responsive, not sluggish. */
static void wipe_transition(void) {
  const int steps = 6;
  for (int i = 1; i <= steps; i++) {
    display_fill_rect(0, 0, DISPLAY_WIDTH * i / steps, DISPLAY_HEIGHT, true);
    display_flush();
    delay_ms(12);
  }
}

void screen_push(const Screen *screen) {
  if (depth >= SCREEN_STACK_DEPTH) {
    return; /* shouldn't happen -- the GUI's nesting is shallow by design -- but a
               silently-ignored push beats corrupting the stack array. */
  }
  wipe_transition();
  stack[depth++] = screen;
  if (screen->on_enter) {
    screen->on_enter();
  }
}

void screen_pop(void) {
  if (depth <= 1) {
    return;
  }
  wipe_transition();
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
