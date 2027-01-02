#include "log.h"
#include "str.h"
#include "systick.h"
#include "usart.h"

#define SIZE 2048U

static char ring[SIZE];
static uint32_t written; /* ever */

static void put(const char *s) {
  usart1_puts(s);
  while (*s) {
    ring[written++ % SIZE] = *s++;
  }
}

void log_line(const char *text) {
  char stamp[16] = "";
  uint32_t ms = systick_millis();
  str_add_int(stamp, (int)(ms / 1000U));
  str_add(stamp, ".");
  str_add_int(stamp, (int)(ms / 100U % 10U));
  str_add(stamp, " ");
  put(stamp);
  put(text);
  put("\r\n");
}

int log_read(int offset, char *out, int max) {
  uint32_t start = written > SIZE ? written - SIZE : 0;
  int n = 0;
  for (uint32_t i = start + (uint32_t)offset; i < written && n < max; i++) {
    out[n++] = ring[i % SIZE];
  }
  return n;
}
