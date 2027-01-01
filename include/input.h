#pragma once
#include "buttons.h"

typedef enum {
  InputPress,  /* went down */
  InputShort,  /* released before it became a long press */
  InputLong,   /* held for 450ms */
  InputRepeat, /* every 110ms while still held after that */
} InputType;

typedef struct {
  Button button;
  InputType type;
} InputEvent;

/* Call every ~5ms from the service task: debounces and queues events, so a press is never
 * missed even if a frame takes a long time to draw. */
void input_scan(void);
bool input_get(InputEvent *out);
/* Debounced "held right now" state, for games. */
bool input_held(Button button);
