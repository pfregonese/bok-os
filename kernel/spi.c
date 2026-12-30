#include "spi.h"
#include "gpio.h"
#include "stm32wb55xx.h"

#define SPI2_AF 5U

static const GpioPin SPI2_SCK = {GPIOD, 1};
static const GpioPin SPI2_MOSI = {GPIOB, 15};

void spi2_init(void) {
  gpio_init_af(&SPI2_SCK, SPI2_AF);
  gpio_init_af(&SPI2_MOSI, SPI2_AF);

  RCC->APB1ENR1 |= RCC_APB1ENR1_SPI2EN;

  /* CR1: master, software NSS (every device on this bus uses a plain GPIO CS, not
   * hardware NSS), BR=011 => APB1(64MHz)/16 = 4MHz, CPOL=0/CPHA=0 (mode 0). */
  SPI2->CR1 = SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI | SPI_CR1_BR_0 | SPI_CR1_BR_1;

  /* CR2: 8-bit data frames (DS=0111) + FIFO RX threshold at quarter-full (FRXTH=1),
   * the pairing this SPI peripheral generation expects for 8-bit transfers. */
  SPI2->CR2 = SPI_CR2_DS_0 | SPI_CR2_DS_1 | SPI_CR2_DS_2 | SPI_CR2_FRXTH;

  SPI2->CR1 |= SPI_CR1_SPE;
}

void spi2_write(const uint8_t *data, size_t len) {
  volatile uint8_t *dr = (volatile uint8_t *)&SPI2->DR;

  for (size_t i = 0; i < len; i++) {
    while (!(SPI2->SR & SPI_SR_TXE_Msk)) {
    }
    *dr = data[i];
  }

  while (SPI2->SR & SPI_SR_BSY_Msk) {
  }
}
