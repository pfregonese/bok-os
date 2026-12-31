#include "spi.h"
#include "gpio.h"
#include "stm32wb55xx.h"
#include "systick.h"

#define SPI2_AF 5U

/* Generous relative to real byte-transfer time at any baud this bus ever runs (worst
 * case, 2MHz div32, is still microseconds/byte) -- this exists purely as a last-resort
 * backstop so a wedged SPI peripheral degrades to one corrupted/skipped frame instead
 * of hanging the calling task (and therefore the whole GUI, since task_gui is the only
 * thing that ever un-blocks it) forever. Added after a real confirmed-on-hardware
 * freeze -- see spi2_set_baud_div()'s comment for the actual root cause found; this is
 * defense in depth on top of that fix, not a replacement for it. */
#define SPI2_TIMEOUT_MS 50U

static const GpioPin SPI2_SCK = {GPIOD, 1};
static const GpioPin SPI2_MISO = {GPIOC, 2};
static const GpioPin SPI2_MOSI = {GPIOB, 15};

static Spi2BaudDiv current_div = SPI2_BR_DIV16; /* matches spi2_init()'s reset value */

void spi2_init(void) {
  gpio_init_af(&SPI2_SCK, SPI2_AF, GPIO_PULL_NONE);
  /* MISO: pull-up, not none -- floats whenever no slave is actively driving it (e.g.
   * between a command's bytes and a card's response, or any time nothing's selected).
   * Confirmed from the official firmware's own SD bus setup (GpioPullUp on MISO in
   * furi_hal_sd.c's sd_spi_bus_rise_up()); missing this reads as electrical noise on
   * that gap, which looks exactly like intermittent, non-deterministic SD failures
   * rather than a logic bug -- and is likely exactly what several of those were. */
  gpio_init_af(&SPI2_MISO, SPI2_AF, GPIO_PULL_UP);
  gpio_init_af(&SPI2_MOSI, SPI2_AF, GPIO_PULL_NONE);

  RCC->APB1ENR1 |= RCC_APB1ENR1_SPI2EN;

  /* CR1: master, software NSS (every device on this bus uses a plain GPIO CS, not
   * hardware NSS), CPOL=0/CPHA=0 (mode 0). BR starts at the display's speed -- existing
   * display code doesn't need to change to keep working. */
  SPI2->CR1 = SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI | (SPI2_BR_DIV16 << SPI_CR1_BR_Pos);

  /* CR2: 8-bit data frames (DS=0111) + FIFO RX threshold at quarter-full (FRXTH=1),
   * the pairing this SPI peripheral generation expects for 8-bit transfers. */
  SPI2->CR2 = SPI_CR2_DS_0 | SPI_CR2_DS_1 | SPI_CR2_DS_2 | SPI_CR2_FRXTH;

  SPI2->CR1 |= SPI_CR1_SPE;
}

void spi2_set_baud_div(Spi2BaudDiv div) {
  /* No-op if this is already the active speed -- real bug found 2026-12-31: every
   * display_flush() call (now happening continuously, ~30 times/sec, once the GUI's
   * redraw loop exists -- a usage pattern no earlier milestone ever exercised) called
   * this unconditionally, disabling and re-enabling SPE roughly 240 times/sec even
   * though the speed never actually changes in that loop (only entering the Files
   * screen, which touches the SD card, ever needs a real speed switch). Confirmed on
   * real hardware: the GUI rendered correctly for a while, then stopped responding to
   * any input entirely while a separate scheduler task kept running -- consistent with
   * task_gui hanging inside this repeated disable/re-enable cycle rather than a logic
   * bug in the menu/screen code itself (which has no unbounded loops). */
  if (div == current_div) {
    return;
  }
  current_div = div;

  /* BR must only be changed while SPE is disabled (RM0434). */
  SPI2->CR1 &= ~SPI_CR1_SPE;
  SPI2->CR1 = (SPI2->CR1 & ~SPI_CR1_BR_Msk) | ((uint32_t)div << SPI_CR1_BR_Pos);
  SPI2->CR1 |= SPI_CR1_SPE;
}

void spi2_write(const uint8_t *data, size_t len) {
  spi2_transfer(data, NULL, len);
}

void spi2_transfer(const uint8_t *tx, uint8_t *rx, size_t len) {
  volatile uint8_t *dr = (volatile uint8_t *)&SPI2->DR;

  for (size_t i = 0; i < len; i++) {
    uint32_t start = systick_millis();
    while (!(SPI2->SR & SPI_SR_TXE_Msk)) {
      if (systick_millis() - start > SPI2_TIMEOUT_MS) {
        return;
      }
    }
    *dr = tx ? tx[i] : 0xFFU;

    start = systick_millis();
    while (!(SPI2->SR & SPI_SR_RXNE_Msk)) {
      if (systick_millis() - start > SPI2_TIMEOUT_MS) {
        return;
      }
    }
    uint8_t received = *dr;
    if (rx) {
      rx[i] = received;
    }
  }

  uint32_t start = systick_millis();
  while (SPI2->SR & SPI_SR_BSY_Msk) {
    if (systick_millis() - start > SPI2_TIMEOUT_MS) {
      return;
    }
  }
}
