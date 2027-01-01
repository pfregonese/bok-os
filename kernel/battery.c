#include "battery.h"
#include "i2c.h"

#define BQ27220 0xAAU
#define BQ25896 0xD6U
#define REG09_BATFET_DLY 0x08U /* wait 10s first */
#define REG09_BATFET_DIS 0x20U /* "ship mode" */
#define REG11_VBUS_GD 0x80U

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

UsbPower battery_usb_power(void) {
  uint8_t v;
  if (!i2c_read(BQ25896, 0x11, &v, 1)) {
    return UsbUnknown;
  }
  return (v & REG11_VBUS_GD) ? UsbPresent : UsbAbsent;
}

void battery_disconnect(void) {
  /* The official firmware first drives PA3 high to keep the external 3.3V rail on, because
   * switching off without it stops the clock's crystal. Bok OS never turns that rail off. */
  uint8_t v;
  if (i2c_read(BQ25896, 0x09, &v, 1)) {
    i2c_write_reg(BQ25896, 0x09, (uint8_t)((v & ~REG09_BATFET_DLY) | REG09_BATFET_DIS));
  }
}
