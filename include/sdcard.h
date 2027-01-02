#pragma once

#include <stdbool.h>
#include <stdint.h>

#define SD_BLOCK_SIZE 512

typedef enum {
  SD_OK = 0,
  SD_ERR_NO_CARD,
  SD_ERR_CMD0_TIMEOUT,
  SD_ERR_CMD8_REJECTED, /* card predates the v2 spec (CMD8-aware) -- not supported */
  SD_ERR_ACMD41_TIMEOUT,
  SD_ERR_CMD58_FAILED,
  SD_ERR_CMD16_FAILED,
  SD_ERR_READ_REJECTED, /* card rejected CMD17 itself (R1 != 0) */
  SD_ERR_READ_TIMEOUT,
  SD_ERR_READ_TOKEN, /* card returned a data-error token instead of the start token */
  SD_ERR_WRITE_REJECTED,
  SD_ERR_WRITE_TIMEOUT,
} SdStatus;

/* True when a card is physically in the slot (SD_CD pin, PC10, confirmed active-low
 * with the official firmware's own card-detect logic -- see docs/HARDWARE.md). Doesn't
 * mean the card has been successfully initialized yet. */
bool sd_is_present(void);

/* Runs the full SD-over-SPI bring-up: >=74 dummy clocks, CMD0, CMD8, ACMD41, CMD58, then
 * CMD16 to fix the block length at 512 (a no-op on SDHC/SDXC, required on SDSC). Only
 * the "v2" path (CMD8-aware cards) is supported -- effectively every real SD/SDHC/SDXC
 * card made since the mid-2000s; genuinely ancient v1 cards are a documented gap, not
 * silently mishandled. */
SdStatus sd_init(void);

SdStatus sd_read_block(uint32_t lba, uint8_t *buf);
SdStatus sd_write_block(uint32_t lba, const uint8_t *buf);
/* How often a block had to be tried again since startup, and the last refusal's R1. */
int sd_retries(uint8_t *last);
