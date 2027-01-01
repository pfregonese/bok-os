#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* I2C1, the board's internal "power" bus (PA9 SCL / PA10 SDA, AF4, 100kHz): LED driver and
 * battery gauge. Addresses are in 8-bit (already shifted) form. Every wait is bounded, so a
 * missing or stuck device returns false instead of hanging. Only the GUI task may call it. */
void i2c_init(void);
bool i2c_write_reg(uint8_t addr8, uint8_t reg, uint8_t value);
bool i2c_read(uint8_t addr8, uint8_t reg, uint8_t *out, size_t len);
