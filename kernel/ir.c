#include "ir.h"
#include "gpio.h"
#include "stm32wb55xx.h"
#include "systick.h"
#include "task.h"

#define CARRIER_ARR 1683U /* 64MHz / 1684 = 38.0kHz */
#define CARRIER_CCR 556U  /* 33% duty */
#define END_GAP_US 20000U
#define MIN_EDGES 7U

static const GpioPin IR_TX = {GPIOB, 9};
static const GpioPin IR_RX = {GPIOA, 0};

static IrSignal capture;
static volatile uint16_t edges; /* edges seen so far, including the first */
static volatile uint32_t last_edge;

/* OC3M: 110 = PWM mode 1 (carrier), 100 = forced inactive (LED off). The output stage stays
 * enabled the whole time, so "off" is a driven low rather than a floating pin. */
static void carrier(bool on) {
  uint32_t mode = on ? (TIM_CCMR2_OC3M_2 | TIM_CCMR2_OC3M_1) : TIM_CCMR2_OC3M_2;
  TIM1->CCMR2 = TIM_CCMR2_OC3PE | mode;
}

void ir_init(void) {
  RCC->APB2ENR |= RCC_APB2ENR_TIM1EN;
  (void)RCC->APB2ENR;
  TIM1->PSC = 0;
  TIM1->ARR = CARRIER_ARR;
  TIM1->CCR3 = CARRIER_CCR;
  carrier(false);
  /* Only the complementary output is routed on this board. With CC3E=0 and CC3NE=1, OC3N
   * follows OC3REF directly when CC3NP=0 (RM0434's output-control table; the official
   * firmware uses the same polarity). */
  TIM1->CCER = TIM_CCER_CC3NE;
  TIM1->EGR = TIM_EGR_UG;
  TIM1->BDTR |= TIM_BDTR_MOE;
  gpio_init_af(&IR_TX, 1, GPIO_PULL_NONE);

  gpio_init_input(&IR_RX, GPIO_PULL_UP);
  SYSCFG->EXTICR[0] &= ~SYSCFG_EXTICR1_EXTI0; /* line 0 = port A */
  EXTI->RTSR1 |= EXTI_RTSR1_RT0;
  EXTI->FTSR1 |= EXTI_FTSR1_FT0;
  NVIC_SetPriority(EXTI0_IRQn, 2); /* above SysTick/PendSV, so timing isn't delayed */
  NVIC_EnableIRQ(EXTI0_IRQn);
}

void EXTI0_IRQHandler(void) {
  uint32_t now = micros();
  EXTI->PR1 = EXTI_PR1_PIF0;
  bool level = gpio_read(&IR_RX) != 0;
  uint16_t n = edges;
  if (n == 0) {
    if (level) {
      return; /* a signal starts with the line going low */
    }
  } else if (n <= IR_MAX_EDGES) {
    uint32_t d = now - last_edge;
    capture.us[n - 1] = d > 0xFFFFU ? 0xFFFFU : (uint16_t)d;
  } else {
    return; /* full: keep what fits */
  }
  last_edge = now;
  edges = (uint16_t)(n + 1);
}

void ir_capture_start(void) {
  EXTI->IMR1 &= ~EXTI_IMR1_IM0;
  edges = 0;
  EXTI->PR1 = EXTI_PR1_PIF0;
  EXTI->IMR1 |= EXTI_IMR1_IM0;
}

void ir_capture_stop(void) {
  EXTI->IMR1 &= ~EXTI_IMR1_IM0;
}

bool ir_capture_take(IrSignal *out) {
  /* Order matters: read last_edge before the clock, or an edge in between looks like a
   * huge gap. */
  uint32_t last = last_edge;
  if (edges == 0 || micros() - last < END_GAP_US || last != last_edge) {
    return false;
  }
  ir_capture_stop();
  uint16_t count = (uint16_t)(edges - 1);
  bool good = count >= MIN_EDGES;
  if (good) {
    out->count = count;
    for (uint16_t i = 0; i < count; i++) {
      out->us[i] = capture.us[i];
    }
  }
  ir_capture_start();
  return good;
}

void ir_send(const IrSignal *signal) {
  TIM1->CR1 |= TIM_CR1_CEN;
  scheduler_lock();
  /* Deadlines are cumulative, so small per-edge overheads don't add up. */
  uint32_t deadline = micros();
  for (uint16_t i = 0; i < signal->count; i++) {
    carrier((i & 1U) == 0);
    deadline += signal->us[i];
    while ((int32_t)(micros() - deadline) < 0) {
    }
  }
  carrier(false);
  scheduler_enable_preemption();
  delay_us(60); /* let the last carrier period drain before stopping the timer */
  TIM1->CR1 &= ~TIM_CR1_CEN;
}
