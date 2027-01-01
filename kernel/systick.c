#include "systick.h"
#include "stm32wb55xx.h"
#include "task.h"

#define SYSCLK_HZ 64000000UL

static volatile uint32_t g_millis = 0;

void systick_init(void) {
  SysTick_Config(SYSCLK_HZ / 1000UL);

  /* TIM2 as a free-running 32-bit microsecond counter. Not the core's own cycle counter:
   * that stops whenever delay_ms() puts the core to sleep. */
  RCC->APB1ENR1 |= RCC_APB1ENR1_TIM2EN;
  (void)RCC->APB1ENR1;
  TIM2->PSC = SYSCLK_HZ / 1000000UL - 1UL;
  TIM2->ARR = 0xFFFFFFFFUL;
  TIM2->EGR = TIM_EGR_UG;
  TIM2->CR1 = TIM_CR1_CEN;
}

void SysTick_Handler(void) {
  g_millis++;
  /* No-ops if no tasks exist yet or preemption hasn't been enabled -- safe to always
   * call, not just once Milestone 3's scheduler is actually in use. */
  scheduler_tick();
}

uint32_t systick_millis(void) {
  return g_millis;
}

void delay_ms(uint32_t ms) {
  uint32_t start = systick_millis();
  while ((systick_millis() - start) < ms) {
    __WFI(); /* sleep until the next tick instead of burning battery */
  }
}

uint32_t micros(void) {
  return TIM2->CNT;
}

void delay_us(uint32_t us) {
  uint32_t start = TIM2->CNT;
  while (TIM2->CNT - start <= us) { /* <= : the first tick may be nearly over already */
  }
}
