#include "gpio.h"

/* GPIOA..GPIOH sit at a fixed 0x400 stride (confirmed against stm32wb55xx.h's GPIOx_BASE
 * macros), and RCC_AHB2ENR's GPIOxEN bits follow the same A..H order starting at bit 0 --
 * so the enable bit for any port is derivable from its base address instead of needing a
 * per-port lookup table. */
static uint32_t ahb2enr_bit_for_port(const GPIO_TypeDef *port) {
  uint32_t index = ((uint32_t)port - GPIOA_BASE) / 0x400UL;
  return 1UL << index;
}

void gpio_init_output(const GpioPin *gpio) {
  RCC->AHB2ENR |= ahb2enr_bit_for_port(gpio->port);

  uint32_t pin = gpio->pin;

  /* MODER: 2 bits/pin, 01 = general-purpose output */
  gpio->port->MODER = (gpio->port->MODER & ~(0x3UL << (pin * 2))) | (0x1UL << (pin * 2));

  /* OTYPER: 0 = push-pull */
  gpio->port->OTYPER &= ~(0x1UL << pin);

  /* OSPEEDR: leave at reset default (low speed) -- plenty for a motor driver GPIO. */

  /* PUPDR: 00 = no pull */
  gpio->port->PUPDR &= ~(0x3UL << (pin * 2));
}

void gpio_init_input(const GpioPin *gpio, GpioPull pull) {
  RCC->AHB2ENR |= ahb2enr_bit_for_port(gpio->port);

  uint32_t pin = gpio->pin;

  /* MODER: 00 = input */
  gpio->port->MODER &= ~(0x3UL << (pin * 2));

  gpio->port->PUPDR = (gpio->port->PUPDR & ~(0x3UL << (pin * 2))) | ((uint32_t)pull << (pin * 2));
}

void gpio_init_af(const GpioPin *gpio, uint32_t af, GpioPull pull) {
  RCC->AHB2ENR |= ahb2enr_bit_for_port(gpio->port);

  uint32_t pin = gpio->pin;

  /* MODER: 10 = alternate function */
  gpio->port->MODER = (gpio->port->MODER & ~(0x3UL << (pin * 2))) | (0x2UL << (pin * 2));

  gpio->port->OTYPER &= ~(0x1UL << pin);
  gpio->port->PUPDR =
      (gpio->port->PUPDR & ~(0x3UL << (pin * 2))) | ((uint32_t)pull << (pin * 2));

  /* AFR[0] = AFRL (pins 0-7), AFR[1] = AFRH (pins 8-15); 4 bits per pin either way. */
  uint32_t afr_index = pin >> 3;
  uint32_t afr_shift = (pin & 0x7U) * 4U;
  gpio->port->AFR[afr_index] =
      (gpio->port->AFR[afr_index] & ~(0xFUL << afr_shift)) | (af << afr_shift);
}

void gpio_set(const GpioPin *gpio) {
  gpio->port->BSRR = (1UL << gpio->pin);
}

void gpio_clear(const GpioPin *gpio) {
  gpio->port->BSRR = (1UL << (gpio->pin + 16));
}

void gpio_toggle(const GpioPin *gpio) {
  gpio->port->ODR ^= (1UL << gpio->pin);
}

int gpio_read(const GpioPin *gpio) {
  return (gpio->port->IDR & (1UL << gpio->pin)) ? 1 : 0;
}
