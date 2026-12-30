#include "cc1101.h"
#include "gpio.h"
#include "spi1.h"
#include "systick.h"

/* Command strobe and status-register addresses, confirmed against the CC1101 datasheet
 * (TI SWRS061I), Table 42 (Command Strobes) and Table 44 (Status Registers Overview). */
#define CC1101_STROBE_SRES 0x30U
#define CC1101_STROBE_SNOP 0x3DU

/* Status registers share the 0x30-0x3D address range with command strobes -- the burst
 * bit (0x40) is what tells the chip "status register read", not "command strobe"
 * (datasheet section 10.2/Table 45). Read bit (0x80) + burst bit (0x40) + base address. */
#define CC1101_STATUS_PARTNUM 0xF0U /* 0x30 | 0xC0 */
#define CC1101_STATUS_VERSION 0xF1U /* 0x31 | 0xC0 */

#define CC1101_PARTNUM_EXPECTED 0x00U /* fixed for every CC1101 (datasheet Table 44) */

static const GpioPin CC1101_CS = {GPIOD, 0};
static const GpioPin CC1101_GDO0 = {GPIOA, 1};

static void cs_select(void) {
  gpio_clear(&CC1101_CS);
}

static void cs_deselect(void) {
  gpio_set(&CC1101_CS);
}

/* "The MCU must wait until SO goes low before starting to transfer the header byte" --
 * confirmed CC1101 datasheet section 10, right after CSn is first pulled low; the SRES
 * manual-reset procedure (section 19.1.2) requires the same wait again afterward, since
 * it restarts the crystal same as any other reset. SO is the same physical pin as SPI1
 * MISO (PB4) -- spi1_miso_level() reads it directly via GPIO IDR. */
static void wait_for_so_low(void) {
  while (spi1_miso_level()) {
  }
}

void cc1101_init(void) {
  gpio_init_output(&CC1101_CS);
  cs_deselect();
  gpio_init_input(&CC1101_GDO0, GPIO_PULL_NONE);

  spi1_init();
  spi1_set_mode(SPI1_MODE0); /* CC1101's mode -- NFC driver will switch back to mode 2
                                 before its own transactions once it exists. */
}

void cc1101_reset(void) {
  cs_select();
  wait_for_so_low();
  spi1_write((const uint8_t[]){CC1101_STROBE_SRES}, 1);
  cs_deselect();
  cs_select();
  wait_for_so_low();
  cs_deselect();
}

uint8_t cc1101_read_status_byte(void) {
  uint8_t tx = CC1101_STROBE_SNOP;
  uint8_t rx = 0;
  cs_select();
  wait_for_so_low();
  spi1_transfer(&tx, &rx, 1);
  cs_deselect();
  return rx;
}

bool cc1101_read_part_info(uint8_t *out_partnum, uint8_t *out_version) {
  uint8_t tx[2];
  uint8_t rx[2];

  cs_select();
  wait_for_so_low();
  tx[0] = CC1101_STATUS_PARTNUM;
  tx[1] = 0xFFU;
  spi1_transfer(tx, rx, 2);
  cs_deselect();
  uint8_t partnum = rx[1];

  cs_select();
  wait_for_so_low();
  tx[0] = CC1101_STATUS_VERSION;
  tx[1] = 0xFFU;
  spi1_transfer(tx, rx, 2);
  cs_deselect();
  uint8_t version = rx[1];

  if (out_partnum) {
    *out_partnum = partnum;
  }
  if (out_version) {
    *out_version = version;
  }
  return partnum == CC1101_PARTNUM_EXPECTED;
}
