#pragma once

#include <stdbool.h>

typedef enum {
  ButtonUp,
  ButtonDown,
  ButtonLeft,
  ButtonRight,
  ButtonOk,
  ButtonBack,
  ButtonCount,
} Button;

void buttons_init(void);

/* Debounced-free raw read, already corrected for each button's pull/polarity -- true
 * means pressed, regardless of whether that button idles high or low in hardware. */
bool button_pressed(Button button);

bool any_button_pressed(void);
