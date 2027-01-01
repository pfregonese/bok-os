#include "light.h"
#include "i2c.h"
#include "systick.h"

#define LP5562 0x60U

void light_init(void) {
  i2c_write_reg(LP5562, 0x0D, 0xFF); /* reset */
  delay_ms(1);
  /* Channel currents used by this board: RGB 5mA, backlight 15mA. */
  i2c_write_reg(LP5562, 0x07, 50);
  i2c_write_reg(LP5562, 0x06, 50);
  i2c_write_reg(LP5562, 0x05, 50);
  i2c_write_reg(LP5562, 0x0F, 150);
  light_rgb(0, 0, 0);
  light_backlight(0);
  i2c_write_reg(LP5562, 0x00, 0xC0); /* CHIP_EN | LOG_EN (perceptually even dimming) */
  delay_ms(1);                       /* the chip needs >488us after enable */
  i2c_write_reg(LP5562, 0x08, 0x61); /* internal clock, power save, high-frequency PWM */
  i2c_write_reg(LP5562, 0x70, 0x00); /* every channel driven straight from its register */
}

void light_backlight(uint8_t level) {
  i2c_write_reg(LP5562, 0x0E, level);
}

void light_rgb(uint8_t r, uint8_t g, uint8_t b) {
  i2c_write_reg(LP5562, 0x04, r);
  i2c_write_reg(LP5562, 0x03, g);
  i2c_write_reg(LP5562, 0x02, b);
}
