#include "spi1.h"
#include "gpio.h"
#include "stm32wb55xx.h"
#include "systick.h"

#define SPI1_AF 5U

/* Same defense-in-depth backstop as SPI2's, added after a real confirmed hang on that
 * bus -- see kernel/spi.c. Generous relative to real byte-transfer time at 8MHz. */
#define SPI1_TIMEOUT_MS 50U

/* APB2 is 64MHz (confirmed for USART1 in Milestone 2 -- SPI1 is on the same bus, see
 * RCC_APB2ENR_SPI1EN). /8 = 8MHz, matching both furi_hal_spi presets used on this bus
 * (preset_1edge_low_8m, preset_2edge_low_8m) -- unlike bus D, nothing on bus R needs a
 * second speed. */
#define SPI1_BR_DIV8 2U

static const GpioPin SPI1_SCK = {GPIOA, 5};
static const GpioPin SPI1_MISO = {GPIOB, 4};
static const GpioPin SPI1_MOSI = {GPIOB, 5};

static Spi1Mode current_mode = SPI1_MODE0; /* matches spi1_init()'s reset value */

void spi1_init(void) {
  gpio_init_af(&SPI1_SCK, SPI1_AF, GPIO_PULL_NONE);
  /* MISO: pull-up, not none -- same reasoning as bus D's MISO (confirmed Milestone 4
   * finding): floats whenever neither CC1101 nor the NFC chip is selected. */
  gpio_init_af(&SPI1_MISO, SPI1_AF, GPIO_PULL_UP);
  gpio_init_af(&SPI1_MOSI, SPI1_AF, GPIO_PULL_NONE);

  RCC->APB2ENR |= RCC_APB2ENR_SPI1EN;

  /* CR1: master, software NSS, mode 0 (CC1101's mode -- the first thing this bus talks
   * to). CR2 set up for 8-bit frames + quarter-full RX FIFO threshold, same pairing bus
   * D's SPI2 needs on this chip generation. */
  SPI1->CR1 = SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI | (SPI1_BR_DIV8 << SPI_CR1_BR_Pos);
  SPI1->CR2 = SPI_CR2_DS_0 | SPI_CR2_DS_1 | SPI_CR2_DS_2 | SPI_CR2_FRXTH;

  SPI1->CR1 |= SPI_CR1_SPE;
  current_mode = SPI1_MODE0; /* the CR1 write above really did put it back in mode 0; if
                                this kept saying MODE1, the next spi1_set_mode(MODE1)
                                would be skipped and NFC would talk in the wrong mode */
}

void spi1_set_mode(Spi1Mode mode) {
  /* No-op if already in this mode -- same defensive fix as spi2_set_baud_div() after
   * the real GUI-freeze bug (see kernel/spi.c), applied here too even though bus R
   * isn't driven in a tight per-frame loop today: cheap, and avoids the same class of
   * unnecessary repeated SPE disable/enable if that ever changes. */
  if (mode == current_mode) {
    return;
  }
  current_mode = mode;

  /* CPOL/CPHA must only be changed while SPE is disabled (RM0434), same rule as BR. */
  SPI1->CR1 &= ~SPI_CR1_SPE;
  if (mode == SPI1_MODE0) {
    SPI1->CR1 &= ~(SPI_CR1_CPOL | SPI_CR1_CPHA);
  } else {
    /* MODE1: CPOL=0, CPHA=1 */
    SPI1->CR1 = (SPI1->CR1 & ~SPI_CR1_CPOL) | SPI_CR1_CPHA;
  }
  SPI1->CR1 |= SPI_CR1_SPE;
}

bool spi1_miso_level(void) {
  return gpio_read(&SPI1_MISO) != 0;
}

void spi1_write(const uint8_t *data, size_t len) {
  spi1_transfer(data, NULL, len);
}

void spi1_transfer(const uint8_t *tx, uint8_t *rx, size_t len) {
  volatile uint8_t *dr = (volatile uint8_t *)&SPI1->DR;

  for (size_t i = 0; i < len; i++) {
    uint32_t start = systick_millis();
    while (!(SPI1->SR & SPI_SR_TXE_Msk)) {
      if (systick_millis() - start > SPI1_TIMEOUT_MS) {
        return;
      }
    }
    *dr = tx ? tx[i] : 0xFFU;

    start = systick_millis();
    while (!(SPI1->SR & SPI_SR_RXNE_Msk)) {
      if (systick_millis() - start > SPI1_TIMEOUT_MS) {
        return;
      }
    }
    uint8_t received = *dr;
    if (rx) {
      rx[i] = received;
    }
  }

  uint32_t start = systick_millis();
  while (SPI1->SR & SPI_SR_BSY_Msk) {
    if (systick_millis() - start > SPI1_TIMEOUT_MS) {
      return;
    }
  }
}
