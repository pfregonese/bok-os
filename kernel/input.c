#include "input.h"
#include "systick.h"

#define QUEUE_LEN 16U
#define DEBOUNCE_SCANS 3
#define LONG_MS 450U
#define REPEAT_MS 110U

/* One writer (service task) and one reader (GUI task), so no lock is needed. */
static volatile InputEvent queue[QUEUE_LEN];
static volatile uint32_t head, tail;

static struct {
  int count;
  volatile bool down;
  bool was_long;
  uint32_t since, next_repeat;
  bool ignored;
} state[ButtonCount];

static void push(Button b, InputType t) {
  if (head - tail < QUEUE_LEN) {
    queue[head % QUEUE_LEN].button = b;
    queue[head % QUEUE_LEN].type = t;
    head++;
  }
}

void input_scan(void) {
  static bool started;
  uint32_t now = systick_millis();
  for (int i = 0; i < ButtonCount; i++) {
    Button b = (Button)i;
    bool raw = button_pressed(b);
    if (!started || state[i].ignored) {
      /* Held since before startup (Back turns the device on): not meant for the GUI. */
      state[i].ignored = raw;
      continue;
    }
    state[i].count = raw != state[i].down ? state[i].count + 1 : 0;
    if (state[i].count >= DEBOUNCE_SCANS) {
      state[i].count = 0;
      state[i].down = raw;
      if (raw) {
        state[i].since = now;
        state[i].was_long = false;
        push(b, InputPress);
      } else if (!state[i].was_long) {
        push(b, InputShort);
      }
    } else if (state[i].down) {
      if (!state[i].was_long && now - state[i].since >= LONG_MS) {
        state[i].was_long = true;
        state[i].next_repeat = now + REPEAT_MS;
        push(b, InputLong);
      } else if (state[i].was_long && (int32_t)(now - state[i].next_repeat) >= 0) {
        state[i].next_repeat = now + REPEAT_MS;
        push(b, InputRepeat);
      }
    }
  }
  started = true;
}

bool input_get(InputEvent *out) {
  if (tail == head) {
    return false;
  }
  out->button = queue[tail % QUEUE_LEN].button;
  out->type = queue[tail % QUEUE_LEN].type;
  tail++;
  return true;
}

bool input_held(Button button) {
  return state[button].down;
}
