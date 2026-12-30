#include "nfc.h"
#include "gpio.h"
#include "spi1.h"
#include "systick.h"

#define NFC_MODE_WRITE 0x00U /* bits7:6 = 00 */
#define NFC_MODE_READ 0x40U  /* bits7:6 = 01 */
#define NFC_MODE_FIFO_READ 0x9FU /* bits7:6 = 10 (FIFO op), C5:C0 = 011111 (read) --
                                     full byte per DS12484 Table 11. */

#define NFC_REG_OP_CONTROL 0x02U
#define NFC_REG_MODE_DEFINITION 0x03U
#define NFC_REG_MAIN_IRQ 0x1AU /* read-only, clears on read (DS12484 Table 62 footnote) */
#define NFC_REG_FIFO_STATUS1 0x1EU /* byte count, low 8 bits (0-512 total) */
#define NFC_REG_FIFO_STATUS2 0x1FU /* byte count, bits 9:8, plus overflow/underflow */
#define NFC_REG_IC_IDENTITY 0x3FU

#define NFC_CMD_SET_DEFAULT 0xC0U      /* full byte, not just a 6-bit code -- DS12484's
                                           direct-command table gives these as complete
                                           SPI byte values (0xC0/0xC1 both work; C0 is a
                                           documented don't-care bit for this command). */
#define NFC_CMD_TRANSMIT_REQA 0xC6U    /* chip generates the 7-bit ISO14443A short frame
                                           itself -- DS12484 Table 13 */
#define NFC_CMD_FIELD_ON 0xC8U         /* "NFC initial field ON": collision avoidance +
                                           field enable, auto-sets tx_en */

/* Operation control register (0x02) bits used here, DS12484 Table 21. */
#define NFC_OP_EN 0x80U       /* bit7 -- oscillator + regulator */
#define NFC_OP_RX_EN 0x40U    /* bit6 -- Rx path */
#define NFC_OP_EN_FD_C0 0x01U /* bit0 of en_fd_c<1:0> -- "01: external field detector
                                  with collision avoidance... must be used in R/W mode
                                  when using NFC field on commands" (Table 21 comment) */

/* Mode definition register (0x03), DS12484 Table 22/23: targ=0 (initiator), om<3:0>
 * =0001 (ISO14443A), tr_am=0 (OOK), nfc_ar<1:0>=00 (no auto field-on). */
#define NFC_MODE_ISO14443A_INITIATOR 0x08U

/* Main interrupt register (0x1A) bits used here, DS12484 Table 62. */
#define NFC_IRQ_OSC 0x80U  /* bit7 -- oscillator frequency stable */
#define NFC_IRQ_RXE 0x10U  /* bit4 -- end of receive */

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

static void direct_command(uint8_t code);

void nfc_reset(void) {
  direct_command(NFC_CMD_SET_DEFAULT);
}

static uint8_t read_register(uint8_t addr) {
  uint8_t tx[2] = {NFC_MODE_READ | addr, 0xFFU};
  uint8_t rx[2];
  cs_select();
  spi1_transfer(tx, rx, 2);
  cs_deselect();
  return rx[1];
}

static void write_register(uint8_t addr, uint8_t value) {
  uint8_t tx[2] = {NFC_MODE_WRITE | addr, value};
  cs_select();
  spi1_write(tx, 2);
  cs_deselect();
}

static void direct_command(uint8_t code) {
  uint8_t tx = code;
  cs_select();
  spi1_write(&tx, 1);
  cs_deselect();
}

/* len capped low (ATQA is 2 bytes) -- a generic larger FIFO read is a later slice's
 * problem, once the actual select/anticollision sequence needs it. */
static void fifo_read(uint8_t *out, uint8_t len) {
  uint8_t tx[1 + 8] = {NFC_MODE_FIFO_READ};
  uint8_t rx[1 + 8];
  for (uint8_t i = 0; i < len; i++) {
    tx[1 + i] = 0xFFU;
  }
  cs_select();
  spi1_transfer(tx, rx, (size_t)(1 + len));
  cs_deselect();
  for (uint8_t i = 0; i < len; i++) {
    out[i] = rx[1 + i];
  }
}

bool nfc_read_ic_identity(uint8_t *out_ic_identity) {
  uint8_t value = read_register(NFC_REG_IC_IDENTITY);
  if (out_ic_identity) {
    *out_ic_identity = value;
  }
  return (value >> 3) == NFC_IC_FAMILY_EXPECTED;
}

bool nfc_field_on_iso14443a(void) {
  write_register(NFC_REG_OP_CONTROL, NFC_OP_EN | NFC_OP_RX_EN | NFC_OP_EN_FD_C0);

  uint32_t start = systick_millis();
  bool osc_stable = false;
  while (systick_millis() - start < 100) {
    if (read_register(NFC_REG_MAIN_IRQ) & NFC_IRQ_OSC) {
      osc_stable = true;
      break;
    }
  }
  if (!osc_stable) {
    return false;
  }

  write_register(NFC_REG_MODE_DEFINITION, NFC_MODE_ISO14443A_INITIATOR);
  direct_command(NFC_CMD_FIELD_ON);
  delay_ms(10); /* generous, undocumented-exact-duration wait for the field-on
                   collision-avoidance sequence to finish -- same category of choice as
                   the RSSI-settle delay in cc1101_rssi_test(). */
  return true;
}

bool nfc_poll_for_tag(uint8_t *out_buf, uint8_t *out_len) {
  direct_command(NFC_CMD_TRANSMIT_REQA);

  uint32_t start = systick_millis();
  bool got_response = false;
  while (systick_millis() - start < 50) {
    if (read_register(NFC_REG_MAIN_IRQ) & NFC_IRQ_RXE) {
      got_response = true;
      break;
    }
  }

  if (!got_response) {
    if (out_len) {
      *out_len = 0;
    }
    return false;
  }

  uint8_t count = read_register(NFC_REG_FIFO_STATUS1); /* low 8 bits -- ATQA (2 bytes)
                                                            never approaches the 9-bit
                                                            range FIFO status 2 adds. */
  if (count > 8) {
    count = 8; /* fifo_read()'s own cap -- see its comment */
  }
  fifo_read(out_buf, count);
  if (out_len) {
    *out_len = count;
  }
  return true;
}
