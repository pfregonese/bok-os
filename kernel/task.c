/*
 * Round-robin scheduler with real Cortex-M4 context switching. One context-switch
 * routine (the second half of PendSV_Handler) is shared by every switch -- the very
 * first task launch, every cooperative yield(), and every preemptive tick -- rather than
 * three different mechanisms, by always switching via the same "restore a task's saved
 * registers and resume it" code path.
 *
 * The one piece that genuinely needs ARM architecture reference material, not just
 * CMSIS headers, is the exception stack frame layout and EXC_RETURN semantics (ARMv7-M
 * Architecture Reference Manual, exception entry/return): on exception entry, hardware
 * pushes R0,R1,R2,R3,R12,LR,PC,xPSR (in that order, R0 at the lowest address) onto
 * whichever stack (MSP or PSP) was active in Thread mode just before the exception --
 * and does so BEFORE the handler's own code starts running, so by the time our C/asm
 * code executes, the Handler is already on MSP regardless, and the interrupted task's
 * R0-R3/R12/LR/PC/xPSR are already safely sitting on ITS OWN (PSP) stack. Software only
 * has to additionally save R4-R11 (hardware doesn't auto-stack those), immediately below
 * that hardware frame. `BX` to EXC_RETURN value 0xFFFFFFFD tells hardware: return to
 * Thread mode, resume using PSP, no floating-point state -- and critically, this
 * unstacking + the switch of active SP to PSP only happens as part of a real exception
 * return; executing a bare `BX 0xFFFFFFFD` from ordinary Thread-mode code does nothing
 * special (there's no active exception for hardware to "return" from), which is exactly
 * why scheduler_start() below can't use this trick for the very first task and instead
 * sets PSP/CONTROL by hand before jumping to the task directly.
 *
 * No FPU context (S16-S31/FPSCR) is saved or restored -- correct only as long as no task
 * uses floating point. Nothing in Bok OS does yet. If that changes, this scheduler needs
 * updating to handle lazy FP stacking (EXC_RETURN bit 4) before any task touches a float.
 */

#include "task.h"
#include "heap.h"
#include "stm32wb55xx.h"

/* The 16-word initial frame layout every new task's stack starts with, matching exactly
 * what the restore half of PendSV_Handler pops: indices 0-7 are the software-saved
 * R4-R11 (in that order), indices 8-15 are the hardware-shaped R0,R1,R2,R3,R12,LR,PC,
 * xPSR that BX EXC_RETURN (or scheduler_start()'s manual equivalent) consumes. */
#define FRAME_WORDS 16
#define FRAME_PC_INDEX 14
#define FRAME_XPSR_INDEX 15

#define XPSR_THUMB_BIT 0x01000000UL

/* volatile + used: PendSV_Handler's asm reads it by name and switches it behind C's back. */
static Task *volatile current_task __attribute__((used)) = NULL;
static Task *last_task = NULL; /* tail of the circular ring, for appending new tasks */
static volatile int preemption_enabled = 0;

static void task_returned_trap(void) {
  /* A task function is `void fn(void)` and is expected to loop forever. If one actually
   * returns, there's no sane caller to return to (its "LR" slot is this trap, not real
   * caller context) -- park here rather than running off into undefined behavior. */
  for (;;) {
  }
}

bool task_create(TaskFn fn, size_t stack_size) {
  if (stack_size < FRAME_WORDS * sizeof(uint32_t)) {
    return false;
  }

  uint8_t *stack_base = (uint8_t *)kmalloc(stack_size);
  Task *t = (Task *)kmalloc(sizeof(Task));
  if (!stack_base || !t) {
    return false;
  }

  uint32_t *stack_top = (uint32_t *)(stack_base + stack_size);
  stack_top -= FRAME_WORDS;

  for (int i = 0; i < FRAME_WORDS; i++) {
    stack_top[i] = 0;
  }
  stack_top[FRAME_PC_INDEX] = (uint32_t)fn;
  stack_top[FRAME_XPSR_INDEX] = XPSR_THUMB_BIT;
  /* The hardware-shaped frame's LR slot (index 13) is what runs if fn() ever returns --
   * point it at the trap rather than leaving it zero (which would fault on branch). */
  stack_top[13] = (uint32_t)task_returned_trap;

  t->sp = stack_top;

  if (current_task == NULL) {
    /* First task ever created -- also the right moment to set PendSV's priority to the
     * same lowest value as SysTick's (SysTick_Config already sets its own). Not strictly
     * required for correctness today (PendSV defaults to priority 0, which is already
     * higher urgency than SysTick's 15 and so can't be preempted by it either way), but
     * explicit and future-proof once real hardware interrupts exist -- PendSV should
     * never delay one of those, only ever run when nothing else needs the CPU. */
    NVIC_SetPriority(PendSV_IRQn, (1UL << __NVIC_PRIO_BITS) - 1UL);
    current_task = t;
    t->next = t;
    last_task = t;
  } else {
    t->next = current_task;
    last_task->next = t;
    last_task = t;
  }
  return true;
}

void scheduler_enable_preemption(void) {
  preemption_enabled = 1;
}

void scheduler_lock(void) {
  preemption_enabled = 0;
}

void scheduler_tick(void) {
  if (preemption_enabled && current_task != NULL) {
    SCB->ICSR = SCB_ICSR_PENDSVSET_Msk;
  }
}

/* Called only from inside PendSV_Handler's asm, between the save and restore halves --
 * never called directly. Plain C function, safe to `bl` into from Handler mode (Handler
 * mode runs on MSP, completely separate from the PSP-based task stacks being switched). */
void scheduler_pick_next(void) {
  current_task = current_task->next;
}

void yield(void) {
  SCB->ICSR = SCB_ICSR_PENDSVSET_Msk;
  __asm volatile("dsb" ::: "memory");
  __asm volatile("isb" ::: "memory");
}

__attribute__((naked)) void PendSV_Handler(void) {
  __asm volatile(
      "mrs r0, psp            \n"
      "stmdb r0!, {r4-r11}    \n" /* save the interrupted task's r4-r11 onto its own
                                      (PSP) stack -- r0-r3/r12/lr/pc/xpsr are already
                                      there, hardware-stacked before this handler ran */
      "ldr r1, =current_task  \n"
      "ldr r1, [r1]           \n"
      "str r0, [r1]           \n" /* current_task->sp = r0 (sp is offset 0 in Task) */
      "push {lr}              \n" /* preserve EXC_RETURN across the bl -- Handler mode
                                      runs on MSP here, this is an ordinary stack push */
      "bl scheduler_pick_next \n"
      "pop {lr}               \n"
      "ldr r1, =current_task  \n"
      "ldr r1, [r1]           \n"
      "ldr r0, [r1]           \n" /* r0 = next task's saved sp */
      "ldmia r0!, {r4-r11}    \n" /* restore r4-r11; r0 now points at the hardware-shaped
                                      frame (R0,R1,R2,R3,R12,LR,PC,xPSR) */
      "msr psp, r0            \n"
      "bx lr                  \n" /* lr still holds the original EXC_RETURN value --
                                      hardware pops the frame from the PSP we just set */
      :
      :
      : "memory");
}

__attribute__((naked)) void scheduler_start(void) {
  __asm volatile(
      /* Every later switch is protected from SysTick racing PendSV by the two sharing
       * the same (lowest) priority -- equal-priority exceptions never nest, so a switch
       * already in progress always runs to completion first. This bootstrap sequence
       * isn't an exception handler itself, so it has no such protection: mask
       * interrupts for the few instructions where PSP is set but CONTROL.SPSEL isn't
       * yet, or vice versa -- a SysTick landing in that gap would call scheduler_tick(),
       * which could set PENDSVSET and fire PendSV_Handler against a PSP that's garbage
       * or a CONTROL state that doesn't match it yet. */
      "cpsid i                \n"
      "ldr r0, =current_task  \n"
      "ldr r0, [r0]           \n"
      "ldr r0, [r0]           \n" /* r0 = current_task->sp */
      "ldmia r0!, {r4-r11}    \n" /* these are zeroed placeholder values for a task that
                                      has never run -- discarded, just keeps r0 correctly
                                      advanced to the hardware-shaped frame's start */
      "msr psp, r0            \n"
      "movs r1, #2            \n"
      "msr control, r1       \n" /* CONTROL.SPSEL=1: Thread mode now uses PSP, not MSP.
                                      Only valid from Thread mode, which main() still is
                                      at this point -- exactly where this must run */
      "isb                    \n" /* required after writing CONTROL before anything
                                      depends on the new stack-pointer selection */
      "ldr r1, [r0, #24]      \n" /* PC is the 7th word (index 6) of the 8-word
                                      hardware-shaped frame starting at r0: R0,R1,R2,R3,
                                      R12,LR,PC,xPSR -> byte offset 6*4 = 24 */
      "cpsie i                \n" /* PSP and CONTROL are both fully consistent now --
                                      safe to let preemption resume before jumping in */
      "bx r1                  \n" /* jump straight into the first task -- not an
                                      exception return (there's no active exception to
                                      return from here), just an ordinary branch */
      :
      :
      : "memory");
}
