#include "ir.h"
#include "gpio.h"
#include "stm32wb55xx.h"

#define IR_TX_AF 1U /* AF1 = TIM1 on PB9 (and TIM2, elsewhere) -- confirmed against the
                        real STM32WB55 datasheet's PB9 alternate-function table. */

/* APB2 is 64MHz (same confirmed value used for USART1/SPI1). PSC=0 -> TIM1 counts at
 * 64MHz directly. ARR = round(64e6/38000) - 1 = 1683 -> actual carrier =
 * 64e6/1684 = 38,004.75Hz, ~0.01% off nominal 38kHz -- well within what any real IR
 * receiver's demodulator bandpass tolerates (typically specified in several-percent
 * terms, not fractions of a percent). */
#define IR_TIM_ARR 1683U
#define IR_TIM_CCR3_33PCT 556U /* round(0.33 * (ARR+1)) = round(0.33*1684) */

static const GpioPin IR_TX = {GPIOB, 9};
static const GpioPin IR_RX = {GPIOA, 0};

void ir_init(void) {
  gpio_init_af(&IR_TX, IR_TX_AF, GPIO_PULL_NONE);
  /* Pull-up: a defensive choice, not a confirmed fact about the real receiver's idle
   * level -- see include/ir.h's header comment. Floating-input risk is the same concern
   * that turned out to matter for SPI MISO in Milestone 4. */
  gpio_init_input(&IR_RX, GPIO_PULL_UP);

  RCC->APB2ENR |= RCC_APB2ENR_TIM1EN;

  TIM1->PSC = 0;
  TIM1->ARR = IR_TIM_ARR;
  TIM1->CCR3 = IR_TIM_CCR3_33PCT;

  /* CCMR2: CH3 in PWM mode 1 (OC3M=110), preload enabled (OC3PE) so CCR3 changes don't
   * glitch the current cycle. CC3S left at reset default (00, output) -- not touched. */
  TIM1->CCMR2 = (TIM1->CCMR2 & ~TIM_CCMR2_OC3M) | TIM_CCMR2_OC3M_1 | TIM_CCMR2_OC3M_2;
  TIM1->CCMR2 |= TIM_CCMR2_OC3PE;

  /* CCER: enable the complementary output (CC3NE) -- PB9 is CH3N, not CH3. CC3NP=1 so
   * CH3N's duty cycle directly matches CCR3/(ARR+1) rather than its complement -- see
   * include/ir.h's header comment on this specific uncertainty. */
  TIM1->CCER = (TIM1->CCER & ~(TIM_CCER_CC3E | TIM_CCER_CC3NE | TIM_CCER_CC3NP)) |
               TIM_CCER_CC3NE | TIM_CCER_CC3NP;

  TIM1->CR1 |= TIM_CR1_ARPE;
  TIM1->EGR = TIM_EGR_UG; /* force CCR3/ARR shadow registers to load immediately,
                              rather than waiting for the first natural update event. */
  TIM1->CR1 |= TIM_CR1_CEN;

  /* BDTR.MOE starts cleared (reset default) -- carrier doesn't reach the pin until
   * ir_tx_set_enabled(true), even though the counter's already running. */
}

void ir_tx_set_enabled(bool on) {
  if (on) {
    TIM1->BDTR |= TIM_BDTR_MOE;
  } else {
    TIM1->BDTR &= ~TIM_BDTR_MOE;
  }
}

bool ir_rx_read(void) {
  return gpio_read(&IR_RX) != 0;
}
