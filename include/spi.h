#pragma once

#include <stddef.h>
#include <stdint.h>

/*
 * SPI2 ("bus D" in the official firmware's naming) -- shared by the display and SD card
 * on real hardware (NFC is actually on SPI1/"bus R" alongside CC1101, not here -- an
 * earlier doc note had this wrong, see docs/HARDWARE.md). SCK=PD1, MISO=PC2, MOSI=PB15,
 * all AF5 -- confirmed against furi_hal_spi_config.c, see docs/HARDWARE.md. Mode 0
 * (CPOL=0, CPHA=0) throughout -- every device on this bus confirmed to want that same
 * mode.
 *
 * Software NSS: every device on this bus uses a plain GPIO chip-select, not SPI2's
 * hardware NSS pin. Only one device is selected (CS low) at a time, so the bus is
 * naturally time-multiplexed -- but the display and the SD card want different clock
 * speeds (display: 4MHz fixed; SD: 2MHz during init, 16MHz after -- both confirmed
 * against the official firmware's own SPI presets). Whichever driver is about to start a
 * transaction is responsible for calling spi2_set_baud_div() first if it needs a speed
 * other than whatever was last set.
 */

typedef enum {
  SPI2_BR_DIV4 = 1U,  /* APB1(64MHz)/4  = 16MHz -- SD, post-init speed */
  SPI2_BR_DIV16 = 3U, /* APB1(64MHz)/16 =  4MHz -- display */
  SPI2_BR_DIV32 = 4U, /* APB1(64MHz)/32 =  2MHz -- SD, init speed */
} Spi2BaudDiv;

void spi2_init(void);

void spi2_set_baud_div(Spi2BaudDiv div);

/* Blocking. Waits for the final byte to finish shifting out (SPI2->SR BSY) before
 * returning -- deasserting a GPIO chip-select before that finishes clips the transfer. */
void spi2_write(const uint8_t *data, size_t len);

/* Full-duplex: sends `len` bytes from `tx`, writes what comes back into `rx`. Either
 * may be NULL (tx NULL sends 0xFF filler, the correct idle byte for every device on this
 * bus; rx NULL discards what comes back). */
void spi2_transfer(const uint8_t *tx, uint8_t *rx, size_t len);
