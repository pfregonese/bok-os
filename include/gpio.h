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

typedef enum {
  GPIO_PULL_NONE = 0, /* PUPDR 00 */
  GPIO_PULL_UP = 1,   /* PUPDR 01 */
  GPIO_PULL_DOWN = 2, /* PUPDR 10 */
} GpioPull;

/* Enables the port's AHB2 clock and configures the pin as push-pull output, no pull. */
void gpio_init_output(const GpioPin *gpio);

/* Enables the port's AHB2 clock and configures the pin as a digital input. */
void gpio_init_input(const GpioPin *gpio, GpioPull pull);

/* Enables the port's AHB2 clock and configures the pin for a peripheral's alternate
 * function (e.g. AF7 for USART1 on PB6/PB7 -- see docs/HARDWARE.md for confirmed AF
 * numbers per peripheral). Push-pull; pull resistor is the caller's choice -- lines a
 * slave actively drives (SPI SCK/MOSI, USART TX) want none, but a line that floats
 * whenever nothing's driving it (SPI MISO when no device is selected, USART RX when the
 * remote end is idle) wants a pull-up, confirmed from the official firmware's own SD
 * bus setup (GpioPullUp on MISO in furi_hal_sd.c's sd_spi_bus_rise_up()) -- a floating
 * input reads electrical noise, which would explain exactly the kind of intermittent,
 * run-to-run-inconsistent failure a deterministic logic bug wouldn't produce. */
void gpio_init_af(const GpioPin *gpio, uint32_t af, GpioPull pull);

void gpio_set(const GpioPin *gpio);
void gpio_clear(const GpioPin *gpio);
void gpio_toggle(const GpioPin *gpio);
int gpio_read(const GpioPin *gpio);
