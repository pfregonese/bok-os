#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef void (*TaskFn)(void);

typedef struct Task {
  uint32_t *sp; /* must stay the first member -- PendSV_Handler's asm assumes offset 0 */
  struct Task *next;
} Task;

/* Creates a task with its own kmalloc'd stack (stack_size bytes) running fn, and adds it
 * to the round-robin ring. Must be called before scheduler_start() -- there's no support
 * yet for creating a task once the scheduler is already running. Returns false if
 * kmalloc failed or stack_size is too small to hold the initial register frame
 * (minimum 64 bytes; real tasks need much more for their own locals/call depth). */
bool task_create(TaskFn fn, size_t stack_size);

/* Enables SysTick-driven preemption: tasks no longer need to call yield() to share the
 * CPU. Call before scheduler_start(). Cooperative-only scheduling is just this never
 * being called -- tasks share the CPU purely by calling yield() themselves. */
void scheduler_enable_preemption(void);

/* Stops time-slicing until scheduler_enable_preemption() is called again, for the few
 * places (IR transmit) that need uninterrupted microsecond timing. Keep it short. */
void scheduler_lock(void);

/* Internal hook for kernel/systick.c's SysTick_Handler -- not part of the public task
 * API. No-ops if preemption hasn't been enabled or no tasks exist yet. */
void scheduler_tick(void);

/* Launches the first created task. Never returns. */
void scheduler_start(void);

/* Cooperative yield: gives up the CPU immediately, switching to the next task in
 * round-robin order. Works regardless of whether preemption is enabled -- it's how a
 * task voluntarily shares the CPU even in (or especially in) cooperative-only mode. */
void yield(void);
