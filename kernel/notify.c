#include "notify.h"
#include "gpio.h"
#include "stm32wb55xx.h"
#include "systick.h"
#include <stddef.h>

static const GpioPin VIBRO = {GPIOA, 8};
static const GpioPin SPEAKER = {GPIOB, 8};

const Note TUNE_BOOT[] = {{523, 70}, {659, 70}, {784, 70}, {1047, 140}, {0, 0}};
const Note TUNE_OK[] = {{1319, 25}, {0, 0}};
const Note TUNE_BACK[] = {{880, 25}, {0, 0}};
const Note TUNE_SCORE[] = {{988, 40}, {1319, 80}, {0, 0}};
const Note TUNE_LOSE[] = {{440, 120}, {349, 120}, {262, 240}, {0, 0}};
const Note TUNE_FOUND[] = {{784, 60}, {0, 30}, {1175, 110}, {0, 0}};

static volatile uint32_t vibro_until;
static volatile bool vibro_on;
static const Note *volatile tune;
static uint32_t note_until;
static bool note_started;
static bool haptics_enabled = true;
static int volume = 2;

static void speaker(uint32_t hz) {
  if (hz == 0 || volume == 0) {
    TIM16->BDTR &= ~TIM_BDTR_MOE;
    TIM16->CR1 &= ~TIM_CR1_CEN;
    return;
  }
  uint32_t arr = 128000U / hz - 1U; /* 64MHz / 500 = 128kHz */
  TIM16->ARR = arr;
  TIM16->CCR1 = (arr / 2U) * (uint32_t)(volume * volume * volume) / 64U + 1U;
  TIM16->EGR = TIM_EGR_UG;
  TIM16->BDTR |= TIM_BDTR_MOE;
  TIM16->CR1 |= TIM_CR1_CEN;
}

void notify_init(void) {
  gpio_clear(&VIBRO);
  gpio_init_output(&VIBRO);
  RCC->APB2ENR |= RCC_APB2ENR_TIM16EN;
  (void)RCC->APB2ENR;
  TIM16->PSC = 499;
  TIM16->CCMR1 = TIM_CCMR1_OC1M_2 | TIM_CCMR1_OC1M_1 | TIM_CCMR1_OC1PE; /* PWM mode 1 */
  TIM16->CCER = TIM_CCER_CC1E;
  gpio_init_af(&SPEAKER, 14, GPIO_PULL_DOWN);
}

void notify_configure(bool haptics, int vol) {
  haptics_enabled = haptics;
  volume = vol;
}

void notify_haptic(uint32_t ms) {
  if (haptics_enabled) {
    vibro_until = systick_millis() + ms;
    vibro_on = true;
    gpio_set(&VIBRO);
  }
}

void notify_tune(const Note *t) {
  if (volume > 0) {
    tune = NULL; /* the service task only ever sees a complete switch */
    note_started = false;
    tune = t;
  }
}

void notify_silence(void) {
  tune = NULL;
  speaker(0);
}

void notify_service(void) {
  uint32_t now = systick_millis();
  if (vibro_on && (int32_t)(now - vibro_until) >= 0) {
    vibro_on = false;
    gpio_clear(&VIBRO);
  }
  const Note *t = tune;
  if (t && (!note_started || (int32_t)(now - note_until) >= 0)) {
    if (note_started) {
      t++;
      tune = t;
    }
    note_started = true;
    if (t->ms == 0) {
      tune = NULL;
      speaker(0);
    } else {
      note_until = now + t->ms;
      speaker(t->hz);
    }
  }
}
