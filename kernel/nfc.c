#include "nfc.h"
#include "gpio.h"
#include "spi1.h"
#include "systick.h"

#define NFC_MODE_WRITE 0x00U /* bits7:6 = 00 */
#define NFC_MODE_READ 0x40U  /* bits7:6 = 01 */
#define NFC_MODE_FIFO_READ 0x9FU /* bits7:6 = 10 (FIFO op), C5:C0 = 011111 (read) --
                                     full byte per DS12484 Table 11. */

#define NFC_REG_IO_CONF2 0x01U
#define NFC_REG_OP_CONTROL 0x02U
#define NFC_REG_MODE_DEFINITION 0x03U
#define NFC_REG_MAIN_IRQ 0x1AU /* read-only, clears on read (DS12484 Table 62 footnote) */
#define NFC_REG_FIFO_STATUS1 0x1EU /* byte count, low 8 bits (0-512 total) */
#define NFC_REG_FIFO_STATUS2 0x1FU /* byte count, bits 9:8, and bits in the last byte (3:1) */
#define NFC_REG_ISO14443A 0x05U
#define NFC_RAW_PARITY 0xC0U /* parity bits are sent and received as they are */
#define NFC_ANTCL 0x01U /* set while several cards may answer at once */
#define NFC_REG_AUX 0x0AU
#define NFC_NO_CRC_RX 0x80U
#define NFC_REG_RX_CONF1 0x0BU
#define NFC_REG_NUM_TX_BYTES1 0x22U /* bit count, high byte */
#define NFC_REG_NUM_TX_BYTES2 0x23U
#define NFC_REG_AD_RESULT 0x25U
#define NFC_REG_ANT_TUNE_A 0x26U
#define NFC_REG_ANT_TUNE_B 0x27U
#define NFC_REG_TX_DRIVER 0x28U
#define NFC_REG_B_CORR_CONF1 0x0CU /* space B */
#define NFC_REG_B_CORR_CONF2 0x0DU /* space B */
#define NFC_REG_AUX_DISPLAY 0x31U
#define NFC_OSC_OK 0x10U /* the oscillator is running steadily now */
#define NFC_REG_IC_IDENTITY 0x3FU

#define NFC_CMD_SET_DEFAULT 0xC0U      /* full byte, not just a 6-bit code -- DS12484's
                                           direct-command table gives these as complete
                                           SPI byte values (0xC0/0xC1 both work; C0 is a
                                           documented don't-care bit for this command). */
#define NFC_CMD_TRANSMIT 0xC5U         /* FIFO contents, without adding a CRC */
#define NFC_CMD_TRANSMIT_WUPA 0xC7U    /* chip generates the 7-bit ISO14443A short frame
                                           itself -- DS12484 Table 13 */
#define NFC_CMD_ADJUST_REGULATORS 0xD6U
#define NFC_CMD_CLEAR_FIFO 0xDBU
#define NFC_CMD_MEASURE_VDD 0xDFU
#define NFC_CMD_SPACE_B 0xFBU          /* prefix: the next register address is in space B */
#define NFC_FIFO_LOAD 0x80U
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
#define NFC_IRQ_COL 0x04U  /* bit2 -- two cards answered with different bits */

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

static void write_register_b(uint8_t addr, uint8_t value) {
  uint8_t tx[3] = {NFC_CMD_SPACE_B, NFC_MODE_WRITE | addr, value};
  cs_select();
  spi1_write(tx, 3);
  cs_deselect();
}

#define FIFO_MAX 24 /* the longest frame needed here: 18 bytes with their parity bits is 21 */

static void fifo_read(uint8_t *out, int len) {
  uint8_t tx[1 + FIFO_MAX] = {NFC_MODE_FIFO_READ};
  uint8_t rx[1 + FIFO_MAX];
  cs_select();
  spi1_transfer(tx, rx, (size_t)(1 + len));
  cs_deselect();
  for (int i = 0; i < len; i++) {
    out[i] = rx[1 + i];
  }
}

static void fifo_load(const uint8_t *data, int len) {
  uint8_t tx[1 + FIFO_MAX] = {NFC_FIFO_LOAD};
  for (int i = 0; i < len; i++) {
    tx[1 + i] = data[i];
  }
  cs_select();
  spi1_write(tx, (size_t)(1 + len));
  cs_deselect();
}

bool nfc_read_ic_identity(uint8_t *out_ic_identity) {
  uint8_t value = read_register(NFC_REG_IC_IDENTITY);
  if (out_ic_identity) {
    *out_ic_identity = value;
  }
  return (value >> 3) == NFC_IC_FAMILY_EXPECTED;
}

/* Needs the oscillator running. */
static void configure_analog(void) {
  /* Tell the chip which supply it has: below 3.6V it must regulate differently. One step of
   * the measurement is 23.4mV. */
  direct_command(NFC_CMD_MEASURE_VDD);
  delay_ms(1);
  uint8_t vdd = read_register(NFC_REG_AD_RESULT);
  uint8_t io = read_register(NFC_REG_IO_CONF2) | 0x04U; /* stronger drive on its data line */
  if (vdd != 0) {
    io = (uint8_t)(vdd < 154U ? io | 0x80U : io & 0x7FU);
  }
  write_register(NFC_REG_IO_CONF2, io);

  write_register(NFC_REG_TX_DRIVER, read_register(NFC_REG_TX_DRIVER) & 0xF0U); /* full power */
  write_register(NFC_REG_ANT_TUNE_A, 0x82U);
  write_register(NFC_REG_ANT_TUNE_B, 0x82U);
  write_register(NFC_REG_RX_CONF1, 0x08U); /* filter for 106kbit/s type A */
  write_register(NFC_REG_RX_CONF1 + 1U, 0x2DU); /* automatic gain, quiet right after sending */
  write_register(NFC_REG_RX_CONF1 + 2U, 0x00U);
  write_register(NFC_REG_RX_CONF1 + 3U, 0x00U);
  write_register_b(NFC_REG_B_CORR_CONF1, 0x51U);
  write_register_b(NFC_REG_B_CORR_CONF2, 0x00U);
  write_register(NFC_REG_AUX, read_register(NFC_REG_AUX) | NFC_NO_CRC_RX); /* checked in code */
  direct_command(NFC_CMD_ADJUST_REGULATORS);
  delay_ms(6);
}

bool nfc_field_on_iso14443a(void) {
  write_register(NFC_REG_OP_CONTROL, NFC_OP_EN | NFC_OP_RX_EN | NFC_OP_EN_FD_C0);

  uint32_t start = systick_millis();
  bool osc_stable = false;
  while (systick_millis() - start < 100) {
    /* The interrupt is reported once and can be missed, so the state is checked as well. */
    if ((read_register(NFC_REG_MAIN_IRQ) & NFC_IRQ_OSC) || (read_register(NFC_REG_AUX_DISPLAY) & NFC_OSC_OK)) {
      osc_stable = true;
      break;
    }
  }
  if (!osc_stable) {
    return false;
  }

  configure_analog();
  write_register(NFC_REG_MODE_DEFINITION, NFC_MODE_ISO14443A_INITIATOR);
  direct_command(NFC_CMD_FIELD_ON);
  delay_ms(10); /* generous, undocumented-exact-duration wait for the field-on
                   collision-avoidance sequence to finish -- same category of choice as
                   the RSSI-settle delay in cc1101_rssi_test(). */
  return true;
}

/* Waits for an answer to whatever was just sent. The interrupt register clears when read, so
 * what it reports is collected along the way. */
static int receive(uint8_t *rx, int max) {
  uint8_t irq = 0;
  uint32_t start = micros();
  while (!(irq & (NFC_IRQ_RXE | NFC_IRQ_COL)) && micros() - start < 5000U) {
    irq |= read_register(NFC_REG_MAIN_IRQ);
  }
  if (irq & NFC_IRQ_COL) {
    return NFC_RX_COLLISION;
  }
  if (!(irq & NFC_IRQ_RXE)) {
    return 0;
  }
  int count = read_register(NFC_REG_FIFO_STATUS1);
  count = count > max ? max : count > FIFO_MAX ? FIFO_MAX : count;
  fifo_read(rx, count);
  return count;
}

static int wake(uint8_t *rx, int max) {
  direct_command(NFC_CMD_CLEAR_FIFO);
  write_register(NFC_REG_ISO14443A, NFC_ANTCL);
  /* With NFC_ANTCL set, the chip shifts the answer by the number of odd bits last sent: left
   * over from an encrypted frame, that garbles it. */
  write_register(NFC_REG_NUM_TX_BYTES2, 0);
  (void)read_register(NFC_REG_MAIN_IRQ);
  direct_command(NFC_CMD_TRANSMIT_WUPA);
  return receive(rx, max);
}

static int exchange(const uint8_t *tx, int len, bool anticollision, uint8_t *rx, int max) {
  direct_command(NFC_CMD_CLEAR_FIFO);
  write_register(NFC_REG_ISO14443A, anticollision ? NFC_ANTCL : 0);
  write_register(NFC_REG_NUM_TX_BYTES1, 0);
  write_register(NFC_REG_NUM_TX_BYTES2, (uint8_t)(len * 8));
  fifo_load(tx, len);
  (void)read_register(NFC_REG_MAIN_IRQ);
  direct_command(NFC_CMD_TRANSMIT);
  return receive(rx, max);
}

static int bits(const uint8_t *tx, int tx_bits, uint8_t *rx, int max_bits, uint32_t timeout_us) {
  direct_command(NFC_CMD_CLEAR_FIFO);
  write_register(NFC_REG_ISO14443A, NFC_RAW_PARITY);
  write_register(NFC_REG_NUM_TX_BYTES1, (uint8_t)(tx_bits >> 8)); /* whole bytes * 8 + bits left */
  write_register(NFC_REG_NUM_TX_BYTES2, (uint8_t)tx_bits);
  fifo_load(tx, (tx_bits + 7) / 8);
  (void)read_register(NFC_REG_MAIN_IRQ);
  direct_command(NFC_CMD_TRANSMIT);
  uint8_t irq = 0;
  uint32_t start = micros();
  while (!(irq & NFC_IRQ_RXE)) {
    if (micros() - start > timeout_us) {
      return 0;
    }
    irq |= read_register(NFC_REG_MAIN_IRQ);
  }
  uint8_t more = read_register(NFC_REG_FIFO_STATUS2);
  int bytes = read_register(NFC_REG_FIFO_STATUS1) | (more & 0xC0) << 2;
  int last = more >> 1 & 7; /* bits used in the last byte, 0 if it is full */
  int count = last ? (bytes - 1) * 8 + last : bytes * 8;
  if (bytes == 0 || bytes > FIFO_MAX || count > max_bits) {
    return 0;
  }
  fifo_read(rx, bytes);
  return count;
}

const NfcRadio NFC_RADIO = {wake, exchange, bits};

CardResult nfc_read_card(NfcCard *out) {
  CardResult r = CardNone;
  for (int i = 0; i < 3; i++) { /* a card interrupted half way ignores the next wake-up */
    r = iso14443a_read_card(&NFC_RADIO, out);
    if (r == CardFound) {
      break;
    }
  }
  return r;
}
