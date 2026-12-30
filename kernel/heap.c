#include "heap.h"
#include <stdint.h>

extern uint8_t _sheap[];
extern uint8_t _eheap[];

static uint8_t *cursor;

void heap_init(void) {
  cursor = _sheap;
}

void *kmalloc(size_t size) {
  size_t aligned = (size + 7U) & ~(size_t)7U;
  if (cursor + aligned > _eheap) {
    return NULL;
  }
  void *ptr = cursor;
  cursor += aligned;
  return ptr;
}

size_t heap_bytes_free(void) {
  return (size_t)(_eheap - cursor);
}
