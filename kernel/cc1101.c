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
#define CC1101_STATUS_RSSI 0xF4U    /* 0x34 | 0xC0 -- same base address as SRX below;
                                       R/W+burst bits (not the address) distinguish
                                       "status register read" from "command strobe". */

#define CC1101_PARTNUM_EXPECTED 0x00U /* fixed for every CC1101 (datasheet Table 44) */

#define CC1101_STROBE_SIDLE 0x36U
#define CC1101_STROBE_SRX 0x34U
#define CC1101_STROBE_SPWD 0x39U

/* Config registers (0x00-0x2E range), single-byte write form: header = addr (R/W=0,
 * burst=0). */
#define CC1101_REG_IOCFG2 0x00U
#define CC1101_REG_MCSM0 0x18U
#define CC1101_REG_FREQ2 0x0DU
#define CC1101_REG_FREQ1 0x0EU
#define CC1101_REG_FREQ0 0x0FU

#define CC1101_RSSI_OFFSET_DB 74 /* Table 31 -- same value at 433MHz and 868MHz */

static const GpioPin CC1101_CS = {GPIOD, 0};
static const GpioPin CC1101_GDO0 = {GPIOA, 1};
static const GpioPin RF_SW_0 = {GPIOC, 4};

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
 * MISO (PB4) -- spi1_miso_level() reads it directly via GPIO IDR.
 *
 * Timeout added after a real confirmed hang elsewhere (kernel/spi.c's
 * spi2_set_baud_div()): this call happens every single frame the Sub-GHz screen is
 * open (cc1101_read_rssi_dbm() -> read_register() -> this), the same "new, never
 * exercised at this frequency before the GUI existed" risk pattern, and it's a bare
 * GPIO poll that spi1_transfer()'s own timeout can't cover since it runs before that
 * call even starts. Bails out rather than risking a second way to wedge task_gui
 * forever. */
#define WAIT_SO_LOW_TIMEOUT_MS 50U

static void wait_for_so_low(void) {
  uint32_t start = systick_millis();
  while (spi1_miso_level()) {
    if (systick_millis() - start > WAIT_SO_LOW_TIMEOUT_MS) {
      return;
    }
  }
}

void cc1101_init(void) {
  gpio_init_output(&CC1101_CS);
  cs_deselect();
  gpio_init_input(&CC1101_GDO0, GPIO_PULL_NONE);
  gpio_init_output(&RF_SW_0);

  spi1_init();
  spi1_set_mode(SPI1_MODE0); /* CC1101's mode -- NFC driver will switch back to mode 2
                                 before its own transactions once it exists. */
}

static void strobe(uint8_t addr) {
  uint8_t tx = addr;
  cs_select();
  wait_for_so_low();
  spi1_write(&tx, 1);
  cs_deselect();
}

void cc1101_reset(void) {
  strobe(CC1101_STROBE_SRES);
  cs_select();
  wait_for_so_low(); /* confirmed: SRES needs this wait a second time too, since it
                         restarts the crystal same as any other reset (section 19.1.2). */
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

static uint8_t read_register(uint8_t header) {
  uint8_t tx[2] = {header, 0xFFU};
  uint8_t rx[2];
  cs_select();
  wait_for_so_low();
  spi1_transfer(tx, rx, 2);
  cs_deselect();
  return rx[1];
}

static void write_register(uint8_t addr, uint8_t value) {
  uint8_t tx[2] = {addr, value};
  cs_select();
  wait_for_so_low();
  spi1_write(tx, 2);
  cs_deselect();
}

bool cc1101_read_part_info(uint8_t *out_partnum, uint8_t *out_version) {
  uint8_t partnum = read_register(CC1101_STATUS_PARTNUM);
  uint8_t version = read_register(CC1101_STATUS_VERSION);

  if (out_partnum) {
    *out_partnum = partnum;
  }
  if (out_version) {
    *out_version = version;
  }
  return partnum == CC1101_PARTNUM_EXPECTED;
}

void cc1101_tune(uint32_t khz) {
  /* Antenna path: the board has separate matching networks for the three bands, picked by
   * RF_SW_0 (PC4) and the CC1101's own GDO2 output. Without this the chip is isolated from
   * the antenna and only ever reports its own noise floor. */
  bool sw0 = khz < 380000U || khz > 500000U;
  bool gdo2_high = khz > 380000U;
  if (sw0) {
    gpio_set(&RF_SW_0);
  } else {
    gpio_clear(&RF_SW_0);
  }
  strobe(CC1101_STROBE_SIDLE);
  write_register(CC1101_REG_IOCFG2, gdo2_high ? 0x6FU : 0x2FU); /* constant 1 / constant 0 */
  uint32_t word = (uint32_t)(((uint64_t)khz << 16) / 26000U); /* 26MHz crystal */
  write_register(CC1101_REG_FREQ2, (uint8_t)(word >> 16));
  write_register(CC1101_REG_FREQ1, (uint8_t)(word >> 8));
  write_register(CC1101_REG_FREQ0, (uint8_t)word);
  write_register(CC1101_REG_MCSM0, 0x18U); /* calibrate the synthesizer on IDLE -> RX; the
                                              reset default never calibrates at all */
  strobe(CC1101_STROBE_SRX);
}

void cc1101_sleep(void) {
  strobe(CC1101_STROBE_SIDLE);
  strobe(CC1101_STROBE_SPWD);
}

int cc1101_read_rssi_dbm(void) {
  uint8_t rssi_dec = read_register(CC1101_STATUS_RSSI);
  int half_dbm = (rssi_dec >= 128U) ? ((int)rssi_dec - 256) : (int)rssi_dec;
  return half_dbm / 2 - CC1101_RSSI_OFFSET_DB;
}
