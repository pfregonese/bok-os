#include "i2c.h"
#include "gpio.h"
#include "stm32wb55xx.h"
#include "systick.h"

/* 100kHz from a 64MHz I2CCLK (PCLK1, the reset-default clock source). */
#define I2C_TIMING_100K 0x10707DBCU
#define I2C_TIMEOUT_MS 5U

static const GpioPin SCL = {GPIOA, 9};
static const GpioPin SDA = {GPIOA, 10};

static void restart(void) {
  I2C1->CR1 &= ~I2C_CR1_PE;
  (void)I2C1->CR1; /* PE must stay low for 3 APB cycles to clear the state machine */
  (void)I2C1->CR1;
  (void)I2C1->CR1;
  I2C1->CR1 |= I2C_CR1_PE;
}

void i2c_init(void) {
  /* If a reset landed in the middle of a read, a device can still be holding SDA low. Nine
   * clocks let it finish its byte and let go. */
  gpio_set(&SCL);
  gpio_init_output(&SCL);
  GPIOA->OTYPER |= 1UL << SCL.pin;
  gpio_init_input(&SDA, GPIO_PULL_NONE);
  for (int i = 0; i < 9 && !gpio_read(&SDA); i++) {
    gpio_clear(&SCL);
    delay_us(5);
    gpio_set(&SCL);
    delay_us(5);
  }

  gpio_init_af(&SCL, 4, GPIO_PULL_NONE);
  gpio_init_af(&SDA, 4, GPIO_PULL_NONE);
  GPIOA->OTYPER |= (1UL << SCL.pin) | (1UL << SDA.pin); /* open drain */

  RCC->APB1ENR1 |= RCC_APB1ENR1_I2C1EN;
  (void)RCC->APB1ENR1;
  I2C1->CR1 = 0;
  I2C1->TIMINGR = I2C_TIMING_100K;
  I2C1->CR1 = I2C_CR1_PE;
}

static bool wait_flag(uint32_t flag) {
  uint32_t start = systick_millis();
  while (!(I2C1->ISR & flag)) {
    if ((I2C1->ISR & I2C_ISR_NACKF) || systick_millis() - start > I2C_TIMEOUT_MS) {
      I2C1->ICR = I2C_ICR_NACKCF | I2C_ICR_STOPCF;
      restart();
      return false;
    }
  }
  return true;
}

static bool finish(void) {
  bool ok = wait_flag(I2C_ISR_STOPF);
  I2C1->ICR = I2C_ICR_STOPCF;
  return ok;
}

bool i2c_write_reg(uint8_t addr8, uint8_t reg, uint8_t value) {
  I2C1->CR2 = addr8 | (2UL << I2C_CR2_NBYTES_Pos) | I2C_CR2_AUTOEND | I2C_CR2_START;
  if (!wait_flag(I2C_ISR_TXIS)) {
    return false;
  }
  I2C1->TXDR = reg;
  if (!wait_flag(I2C_ISR_TXIS)) {
    return false;
  }
  I2C1->TXDR = value;
  return finish();
}

bool i2c_read(uint8_t addr8, uint8_t reg, uint8_t *out, size_t len) {
  I2C1->CR2 = addr8 | (1UL << I2C_CR2_NBYTES_Pos) | I2C_CR2_START;
  if (!wait_flag(I2C_ISR_TXIS)) {
    return false;
  }
  I2C1->TXDR = reg;
  if (!wait_flag(I2C_ISR_TC)) {
    return false;
  }
  I2C1->CR2 = addr8 | I2C_CR2_RD_WRN | ((uint32_t)len << I2C_CR2_NBYTES_Pos) |
              I2C_CR2_AUTOEND | I2C_CR2_START;
  for (size_t i = 0; i < len; i++) {
    if (!wait_flag(I2C_ISR_RXNE)) {
      return false;
    }
    out[i] = (uint8_t)I2C1->RXDR;
  }
  return finish();
}
