#include "battery.h"
#include "i2c.h"

#define BQ27220 0xAAU

static bool word(uint8_t cmd, int *out, bool is_signed) {
  uint8_t b[2];
  if (!i2c_read(BQ27220, cmd, b, 2)) {
    return false;
  }
  uint16_t v = (uint16_t)(b[0] | (b[1] << 8));
  *out = is_signed ? (int)(int16_t)v : (int)v;
  return true;
}

void battery_read(BatteryInfo *out) {
  BatteryInfo b = {0};
  int decikelvin = 0;
  b.valid = word(0x2C, &b.percent, false) && word(0x08, &b.millivolts, false) &&
            word(0x0C, &b.milliamps, true) && word(0x28, &decikelvin, false) &&
            word(0x2E, &b.health, false);
  b.temp_c = (decikelvin - 2731) / 10;
  if (b.percent > 100) {
    b.valid = false;
  }
  *out = b;
}
