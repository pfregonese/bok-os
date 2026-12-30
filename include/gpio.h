/*
 * Minimal register-level GPIO driver. No HAL abstraction layers -- this is the whole
 * driver: four operations, each a handful of register writes.
 */
#pragma once

#include "stm32wb55xx.h"

typedef struct {
  GPIO_TypeDef *port;
  uint32_t pin; /* 0-15 */
} GpioPin;

/* Enables the port's AHB2 clock and configures the pin as push-pull output, no pull. */
void gpio_init_output(const GpioPin *gpio);

void gpio_set(const GpioPin *gpio);
void gpio_clear(const GpioPin *gpio);
void gpio_toggle(const GpioPin *gpio);
