/*
 * Button pins and their pull/inversion are both confirmed against the official firmware's
 * furi_hal_resources.c, not assumed: Up/Down/Left/Right/Back are wired to switch-to-ground
 * with an internal pull-up (idle high, pressed reads low -- "inverted" in their terms). OK
 * is wired to switch-to-Vdd with an internal pull-down (idle low, pressed reads high --
 * not inverted). button_pressed() below does that inversion once, here, so callers never
 * have to think about which buttons are "backwards."
 */

#include "buttons.h"
#include "gpio.h"
#include <stddef.h>

typedef struct {
  GpioPin gpio;
  GpioPull pull;
  bool inverted; /* true: pressed == gpio_read() == 0 */
} ButtonConfig;

static const ButtonConfig BUTTONS[ButtonCount] = {
    [ButtonUp] = {{GPIOB, 10}, GPIO_PULL_UP, true},
    [ButtonDown] = {{GPIOC, 6}, GPIO_PULL_UP, true},
    [ButtonLeft] = {{GPIOB, 11}, GPIO_PULL_UP, true},
    [ButtonRight] = {{GPIOB, 12}, GPIO_PULL_UP, true},
    [ButtonOk] = {{GPIOH, 3}, GPIO_PULL_DOWN, false},
    [ButtonBack] = {{GPIOC, 13}, GPIO_PULL_UP, true},
};

void buttons_init(void) {
  for (int i = 0; i < ButtonCount; i++) {
    gpio_init_input(&BUTTONS[i].gpio, BUTTONS[i].pull);
  }
}

bool button_pressed(Button button) {
  int raw = gpio_read(&BUTTONS[button].gpio);
  return BUTTONS[button].inverted ? (raw == 0) : (raw == 1);
}

bool any_button_pressed(void) {
  for (int i = 0; i < ButtonCount; i++) {
    if (button_pressed((Button)i)) {
      return true;
    }
  }
  return false;
}
