/*
 * SD-over-SPI driver. The protocol itself (command frame format, R1/R3/R7 response
 * shapes, CMD0/CMD8/ACMD41/CMD58 bring-up sequence, data tokens) is the public SD
 * Simplified Physical Layer Specification, not something copied from any particular
 * implementation. Two things that aren't in the spec summary and were confirmed instead
 * against the official firmware's actual working code (targets/f7/furi_hal/furi_hal_sd.c
 * -- read as a hardware-fact reference, same boundary as the pin map and display bring-up
 * elsewhere in this project; this driver's code is original):
 *   - the fixed CRC bytes CMD0 and CMD8 need even with CRC checking otherwise disabled
 *     (0x95 and 0x87 respectively -- these are standardized constants, not board-specific,
 *     but worth confirming against real working code rather than trusting memory for
 *     something a single wrong bit would quietly break).
 *   - the clock speeds that actually work on this hardware: 2MHz during the CMD0..CMD58
 *     bring-up sequence, 16MHz after -- both match the official firmware's own SPI presets
 *     exactly (furi_hal_spi_bus_handle_sd_slow / _fast).
 *
 * SD_CS (PC12) and SD_CD (PC10, active-low with an internal pull-up -- also confirmed
 * against the official firmware's furi_hal_sd_is_present()) are both plain GPIOs, not
 * part of SPI2 itself. Only the "v2" bring-up path (CMD8-aware cards) is implemented --
 * genuinely ancient pre-2006 cards that reject CMD8 are a documented gap, not silently
 * mishandled (SD_ERR_CMD8_REJECTED is returned, not ignored).
 */

#include "sdcard.h"
#include "gpio.h"
#include "spi.h"
#include "systick.h"

#define SD_DUMMY 0xFFU
#define SD_CMD_LEN 6

static const GpioPin SD_CS = {GPIOC, 12};
static const GpioPin SD_CD = {GPIOC, 10};

static bool sd_high_capacity = false;
static int retries;
static uint8_t last_refusal; /* R1 of the last refused command */

typedef struct {
  uint8_t r1;
  uint8_t bytes[4]; /* R3/R7 responses: 4 bytes following r1 (OCR, or the CMD8 echo) */
} SdResponse;

static void cs_select(void) {
  gpio_clear(&SD_CS);
}

static void cs_deselect(void) {
  gpio_set(&SD_CS);
}

static uint8_t spi_byte(uint8_t tx) {
  uint8_t rx;
  spi2_transfer(&tx, &rx, 1);
  return rx;
}

static void spi_dummy(int count) {
  for (int i = 0; i < count; i++) {
    spi_byte(SD_DUMMY);
  }
}

/* Sends a 6-byte command frame, selecting the card first. Leaves the card selected --
 * callers needing more response/data bytes read them before calling
 * sd_deselect_and_clock(). The R1 byte itself is polled for up to 8 byte-times (NCR,
 * per spec: 1-8 byte-times between command and response), not just read once. */
static SdResponse sd_cmd(uint8_t cmd, uint32_t arg, uint8_t crc, int extra_bytes) {
  SdResponse resp = {0xFF, {0xFF, 0xFF, 0xFF, 0xFF}};
  uint8_t frame[SD_CMD_LEN] = {
      (uint8_t)(0x40U | cmd), (uint8_t)(arg >> 24), (uint8_t)(arg >> 16),
      (uint8_t)(arg >> 8),    (uint8_t)(arg),        (uint8_t)(crc | 0x01U),
  };

  /* The display shares this bus, so the card may not have been clocked for a while. It needs
   * at least one byte after being selected before it can take a command, and holds the line low
   * while it's busy. Found on the device (2027-01-01): without this, the first command after
   * each screen refresh was refused. */
  cs_select();
  spi_byte(SD_DUMMY);
  if (cmd != 0) {
    uint32_t start = systick_millis();
    while (spi_byte(SD_DUMMY) != SD_DUMMY && systick_millis() - start < 300U) {
    }
  }
  spi2_write(frame, SD_CMD_LEN);

  for (int i = 0; i < 9; i++) { /* a real R1 always has its top bit clear */
    resp.r1 = spi_byte(SD_DUMMY);
    if (!(resp.r1 & 0x80U)) {
      break;
    }
  }
  for (int i = 0; i < extra_bytes; i++) {
    resp.bytes[i] = spi_byte(SD_DUMMY);
  }
  return resp;
}

static void sd_deselect_and_clock(void) {
  cs_deselect();
  spi_byte(SD_DUMMY); /* one extra clock after deselect -- standard practice, lets the
                          card finish internally before the next command selects it */
}

bool sd_is_present(void) {
  return !gpio_read(&SD_CD);
}

SdStatus sd_init(void) {
  gpio_init_input(&SD_CD, GPIO_PULL_UP);
  gpio_init_output(&SD_CS);
  cs_deselect();

  if (!sd_is_present()) {
    return SD_ERR_NO_CARD;
  }

  sd_high_capacity = false;
  spi2_set_baud_div(SPI2_BR_DIV32); /* 2MHz for the bring-up sequence */

  spi_dummy(10); /* >=74 clocks with CS high and MOSI high (0xFF bytes) -- card power-up */

  /* CMD0 (GO_IDLE_STATE): retry until the card responds "idle" (R1 == 0x01). */
  uint8_t r1 = 0xFF;
  uint32_t start = systick_millis();
  do {
    r1 = sd_cmd(0, 0, 0x95, 0).r1;
    sd_deselect_and_clock();
    if (r1 == 0x01U) {
      break;
    }
  } while (systick_millis() - start < 500U);
  if (r1 != 0x01U) {
    return SD_ERR_CMD0_TIMEOUT;
  }

  /* CMD8 (SEND_IF_COND): 0x1AA = 2.7-3.6V range + check pattern 0xAA. A v2+ card echoes
   * the pattern back in the low byte of the R7 response. */
  SdResponse r8 = sd_cmd(8, 0x1AA, 0x87, 4);
  sd_deselect_and_clock();
  if ((r8.r1 & 0x04U) || r8.bytes[2] != 0x01U || r8.bytes[3] != 0xAAU) {
    return SD_ERR_CMD8_REJECTED;
  }

  /* ACMD41 (APP_SEND_OP_COND) with HCS set: retry until the card leaves idle state. */
  start = systick_millis();
  do {
    sd_cmd(55, 0, 0xFF, 0); /* APP_CMD must immediately precede every ACMD */
    sd_deselect_and_clock();
    r1 = sd_cmd(41, 0x40000000U, 0xFF, 0).r1;
    sd_deselect_and_clock();
    if (r1 == 0x00U) {
      break;
    }
  } while (systick_millis() - start < 1000U);
  if (r1 != 0x00U) {
    return SD_ERR_ACMD41_TIMEOUT;
  }

  /* CMD58 (READ_OCR): bit 6 of the first OCR byte is CCS (Card Capacity Status) -- set
   * on SDHC/SDXC cards, which address blocks directly rather than by byte offset. */
  SdResponse r58 = sd_cmd(58, 0, 0xFF, 4);
  sd_deselect_and_clock();
  if (r58.r1 != 0x00U) {
    return SD_ERR_CMD58_FAILED;
  }
  sd_high_capacity = (r58.bytes[0] & 0x40U) != 0;

  /* CMD16 (SET_BLOCKLEN): required to fix SDSC cards at 512 bytes/block (they default to
   * a variable length); a no-op on SDHC/SDXC (already fixed at 512) -- sending it
   * unconditionally is harmless and simpler than branching on card type here too. */
  if (sd_cmd(16, SD_BLOCK_SIZE, 0xFF, 0).r1 != 0x00U) {
    sd_deselect_and_clock();
    return SD_ERR_CMD16_FAILED;
  }
  sd_deselect_and_clock();

  spi2_set_baud_div(SPI2_BR_DIV4); /* 16MHz for normal operation */
  return SD_OK;
}

static SdStatus sd_wait_token(uint8_t expect, uint32_t timeout_ms) {
  uint32_t start = systick_millis();
  do {
    uint8_t token = spi_byte(SD_DUMMY);
    if (token == expect) {
      return SD_OK;
    }
    if (token != SD_DUMMY) {
      /* not the start token and not just "still waiting" (0xFF) -- a data-error token */
      return SD_ERR_READ_TOKEN;
    }
  } while (systick_millis() - start < timeout_ms);
  return SD_ERR_READ_TIMEOUT;
}

static SdStatus read_once(uint32_t lba, uint8_t *buf) {
  /* The bus is shared with the display, which runs at its own fixed speed and leaves
   * the bus set to it (kernel/display.c). Asserting our own speed here rather than
   * trusting sd_init() having set it last is what makes that sharing safe once a real
   * app interleaves display updates with file I/O, not just in today's tests where
   * sd_init() always happens to run immediately beforehand. */
  spi2_set_baud_div(SPI2_BR_DIV4);

  uint32_t addr = sd_high_capacity ? lba : lba * SD_BLOCK_SIZE;

  SdResponse r = sd_cmd(17, addr, 0xFF, 0); /* READ_SINGLE_BLOCK */
  if (r.r1 != 0x00U) {
    last_refusal = r.r1;
    sd_deselect_and_clock();
    return SD_ERR_READ_REJECTED;
  }

  SdStatus status = sd_wait_token(0xFE, 200);
  if (status == SD_OK) {
    spi2_transfer(NULL, buf, SD_BLOCK_SIZE);
    spi_dummy(2); /* trailing CRC bytes -- always sent by the card regardless of whether
                     CRC checking is enabled, must still be clocked out */
  }
  sd_deselect_and_clock();
  return status;
}

static SdStatus write_once(uint32_t lba, const uint8_t *buf) {
  spi2_set_baud_div(SPI2_BR_DIV4); /* see sd_read_block()'s comment -- shared bus */

  uint32_t addr = sd_high_capacity ? lba : lba * SD_BLOCK_SIZE;

  SdResponse r = sd_cmd(24, addr, 0xFF, 0); /* WRITE_BLOCK */
  if (r.r1 != 0x00U) {
    last_refusal = r.r1;
    sd_deselect_and_clock();
    return SD_ERR_WRITE_REJECTED;
  }

  spi_byte(0xFE); /* start token -- the host sends this one, unlike on a read */
  spi2_write(buf, SD_BLOCK_SIZE);
  spi_dummy(2); /* CRC, dummy (checking disabled) -- still required by the data packet
                   format, the card expects exactly two bytes here regardless */

  uint8_t data_response = spi_byte(SD_DUMMY);
  if ((data_response & 0x1FU) != 0x05U) {
    sd_deselect_and_clock();
    return SD_ERR_WRITE_REJECTED;
  }

  /* Card holds MISO low while busy programming flash -- poll until it releases. */
  uint32_t start = systick_millis();
  while (spi_byte(SD_DUMMY) != SD_DUMMY) {
    if (systick_millis() - start > 500U) {
      sd_deselect_and_clock();
      return SD_ERR_WRITE_TIMEOUT;
    }
  }

  sd_deselect_and_clock();
  return SD_OK;
}

/* Reading or writing a block again is always safe, so one bad moment on the bus isn't an error. */
#define TRIES 4

SdStatus sd_read_block(uint32_t lba, uint8_t *buf) {
  SdStatus r = read_once(lba, buf);
  for (int i = 1; i < TRIES && r != SD_OK; i++) {
    retries++;
    r = read_once(lba, buf);
  }
  return r;
}

SdStatus sd_write_block(uint32_t lba, const uint8_t *buf) {
  SdStatus r = write_once(lba, buf);
  for (int i = 1; i < TRIES && r != SD_OK; i++) {
    retries++;
    r = write_once(lba, buf);
  }
  return r;
}

int sd_retries(uint8_t *last) {
  *last = last_refusal;
  return retries;
}
