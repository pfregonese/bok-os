#pragma once

#include <stddef.h>

/* Bump allocator, not a free-list: kmalloc only ever moves the cursor forward, nothing
 * is ever freed. Deliberate for now -- the first thing this allocates is per-task stacks
 * at scheduler startup, which live for the task's entire lifetime, so "never freed" costs
 * nothing yet. Revisit with a real free-list if/when tasks are ever created and destroyed
 * dynamically at runtime, not just once at boot. */

void heap_init(void);

/* 8-byte aligned. Returns NULL if the heap is exhausted -- always check. */
void *kmalloc(size_t size);

size_t heap_bytes_free(void);
