#include "nfc.h"
#include "gpio.h"
#include "spi1.h"

#define NFC_MODE_WRITE 0x00U /* bits7:6 = 00 */
#define NFC_MODE_READ 0x40U  /* bits7:6 = 01 */

#define NFC_REG_IC_IDENTITY 0x3FU

#define NFC_CMD_SET_DEFAULT 0xC0U /* full byte, not just a 6-bit code -- DS12484's
                                      direct-command table gives these as complete SPI
                                      byte values (0xC0/0xC1 both work; C0 is a
                                      documented don't-care bit for this command). */

#define NFC_IC_FAMILY_EXPECTED 0x05U /* ic_type[4:0] = 00101 for every ST25R3916/7,
                                         DS12484 Table 117 -- independent of revision. */

static const GpioPin NFC_CS = {GPIOE, 4};

static void cs_select(void) {
  gpio_clear(&NFC_CS);
}

static void cs_deselect(void) {
  gpio_set(&NFC_CS);
}

void nfc_init(void) {
  gpio_init_output(&NFC_CS);
  cs_deselect();

  spi1_init();
  spi1_set_mode(SPI1_MODE1); /* CC1101 will switch bus R back to mode 0 before its own
                                 next transaction. */
}

void nfc_reset(void) {
  uint8_t tx = NFC_CMD_SET_DEFAULT;
  cs_select();
  spi1_write(&tx, 1);
  cs_deselect();
}

bool nfc_read_ic_identity(uint8_t *out_ic_identity) {
  uint8_t tx[2] = {NFC_MODE_READ | NFC_REG_IC_IDENTITY, 0xFFU};
  uint8_t rx[2];

  cs_select();
  spi1_transfer(tx, rx, 2);
  cs_deselect();

  uint8_t value = rx[1];
  if (out_ic_identity) {
    *out_ic_identity = value;
  }
  return (value >> 3) == NFC_IC_FAMILY_EXPECTED;
}
