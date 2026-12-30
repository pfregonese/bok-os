#include "usart.h"
#include "gpio.h"
#include "stm32wb55xx.h"

#define PCLK2_HZ 64000000UL /* APB2 prescaler is left at /1 in clock_init() */
#define BAUD_RATE 115200UL
#define USART1_AF 7U

static const GpioPin USART1_TX = {GPIOB, 6};
static const GpioPin USART1_RX = {GPIOB, 7};

void usart1_init(void) {
  /* Both TX and RX use a pull-up, confirmed against the official firmware's own USART1
   * config (furi_hal_serial.c) -- not just RX, which would've been the more obvious
   * guess (idle-high UART convention). Matching exactly rather than assuming. */
  gpio_init_af(&USART1_TX, USART1_AF, GPIO_PULL_UP);
  gpio_init_af(&USART1_RX, USART1_AF, GPIO_PULL_UP);

  RCC->APB2ENR |= RCC_APB2ENR_USART1EN;

  /* BRR formula for 16x oversampling (OVER8=0, the reset default -- left untouched):
   * BRR = (PCLK + baud/2) / baud. Matches ST's own __LL_USART_DIV_SAMPLING16 macro. */
  USART1->BRR = (uint16_t)((PCLK2_HZ + (BAUD_RATE / 2U)) / BAUD_RATE);

  USART1->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE;
}

void usart1_putc(char c) {
  while (!(USART1->ISR & USART_ISR_TXE_TXFNF_Msk)) {
  }
  USART1->TDR = (uint8_t)c;
}

void usart1_puts(const char *s) {
  while (*s) {
    usart1_putc(*s++);
  }
}
