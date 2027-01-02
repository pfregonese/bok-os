#include "battery.h"
#include "i2c.h"
#include "str.h"

#define BQ27220 0xAAU
#define BQ25896 0xD6U
#define REG03_CHG_CONFIG 0x10U /* charging allowed */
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
  if (!(v & REG11_VBUS_GD)) {
    return UsbAbsent;
  }
  /* The charger keeps its settings for as long as the battery lasts, and arrived here with
   * charging switched off and its watchdog disabled, so it never turned itself back on (found
   * on the device, 2027-01-01). Voltage and current limits stay as they are; the chip itself
   * stops when full or if the battery is too hot or cold. */
  uint8_t c;
  if (i2c_read(BQ25896, 0x03, &c, 1) && !(c & REG03_CHG_CONFIG)) {
    i2c_write_reg(BQ25896, 0x03, (uint8_t)(c | REG03_CHG_CONFIG));
  }
  return UsbPresent;
}

void battery_disconnect(void) {
  /* The official firmware first drives PA3 high to keep the external 3.3V rail on, because
   * switching off without it stops the clock's crystal. Bok OS never turns that rail off. */
  uint8_t v;
  if (i2c_read(BQ25896, 0x09, &v, 1)) {
    i2c_write_reg(BQ25896, 0x09, (uint8_t)((v & ~REG09_BATFET_DLY) | REG09_BATFET_DIS));
  }
}

/* For the "power" command: every charger register, then the gauge's main words. Reads only. */
void battery_describe(char *out) {
  out[0] = '\0';
  str_add(out, "charger");
  for (uint8_t reg = 0; reg <= 0x14U; reg++) {
    uint8_t v;
    str_add(out, " ");
    if (i2c_read(BQ25896, reg, &v, 1)) {
      str_add_hex2(out, v);
    } else {
      str_add(out, "--");
    }
  }
  static const uint8_t WORDS[] = {0x06, 0x08, 0x0A, 0x0C, 0x10, 0x12, 0x14, 0x2C, 0x3A, 0x3C};
  str_add(out, "\r\ngauge");
  for (unsigned i = 0; i < sizeof WORDS; i++) {
    int v;
    str_add(out, " ");
    str_add_hex2(out, WORDS[i]);
    str_add(out, "=");
    if (word(WORDS[i], &v, false)) {
      str_add_hex2(out, (uint8_t)(v >> 8));
      str_add_hex2(out, (uint8_t)v);
    } else {
      str_add(out, "--");
    }
  }
  str_add(out, "\r\n");
}
