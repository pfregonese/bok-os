#include "systick.h"
#include "stm32wb55xx.h"

#define SYSCLK_HZ 64000000UL

static volatile uint32_t g_millis = 0;

void systick_init(void) {
  SysTick_Config(SYSCLK_HZ / 1000UL);
}

void SysTick_Handler(void) {
  g_millis++;
}

uint32_t systick_millis(void) {
  return g_millis;
}

void delay_ms(uint32_t ms) {
  uint32_t start = systick_millis();
  while ((systick_millis() - start) < ms) {
  }
}
