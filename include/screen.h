#pragma once

#include "buttons.h"

/*
 * A minimal screen stack -- Bok OS's answer to "app switching." No heap allocation:
 * a fixed-depth static stack of Screen pointers, since the GUI's nesting (main menu ->
 * one app -> maybe one dialog inside it) never needs to go deep.
 */

typedef struct Screen {
  void (*on_enter)(void); /* called once when this screen becomes current -- may be
                              NULL for screens with no setup to do */
  void (*render)(void);   /* called every frame -- draws to the framebuffer and
                              flushes; required */
  void (*on_button)(Button button); /* called once per newly-pressed button (edge-
                                        triggered, not held-repeat); required */
} Screen;

void screen_push(const Screen *screen);

/* No-op if already at the root screen -- there's always something to show. */
void screen_pop(void);

/* Polls all buttons for new presses (edge-triggered) and dispatches at most one to the
 * current screen's on_button(), then calls the current screen's render(). Call this
 * once per GUI loop iteration. */
void screen_run_once(void);
