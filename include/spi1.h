#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * SPI1 ("bus R" in the official firmware's naming) -- shared by the CC1101 Sub-GHz radio
 * and the ST25R3916 NFC chip on real hardware. SCK=PA5, MISO=PB4, MOSI=PB5, all AF5 --
 * confirmed against furi_hal_spi_config.c, see docs/HARDWARE.md.
 *
 * Unlike SPI2/"bus D" (one mode for every device on the bus), the two devices here want
 * different SPI modes: CC1101 is mode 0 (CPOL=0, CPHA=0, `preset_1edge_low_8m`), NFC is
 * mode 1 (CPOL=0, CPHA=1, `preset_2edge_low_8m` -- "2edge" names which SCLK edge data is
 * valid/sampled on, i.e. CPHA, not CPOL; "low" names CPOL=0, same idle-low clock as
 * CC1101). **Corrected 2026-12-30**: this was first documented here as mode 2 (CPOL=1,
 * CPHA=0), inferred from the preset name alone without the real chip datasheet in hand
 * -- wrong. The ST25R3916/7 datasheet (DS12484) states its SPI requirement directly and
 * unambiguously: "a standard serial peripheral interface with clock polarity of 0, a
 * clock phase of 1" -- mode 1, not mode 2. Software NSS throughout, same as bus D.
 * Whichever driver is about to start a transaction is responsible for calling
 * spi1_set_mode() first if it needs a mode other than whatever was last set.
 */

typedef enum {
  SPI1_MODE0 = 0, /* CPOL=0, CPHA=0 -- CC1101 */
  SPI1_MODE1 = 1, /* CPOL=0, CPHA=1 -- NFC (ST25R3916), confirmed against its own
                      datasheet (DS12484), not inferred from the Flipper preset name */
} Spi1Mode;

void spi1_init(void);

void spi1_set_mode(Spi1Mode mode);

/* Raw electrical level of the MISO/SO pin, read directly via GPIO IDR -- works
 * regardless of SPI1 owning the pin's alternate-function mux, since IDR always reflects
 * the pin's actual input state. CC1101 needs this: its SO pin (shared with MISO) must be
 * observed going low before the chip will accept a header byte, both at CS-assert and
 * after an SRES reset (confirmed CC1101 datasheet, SWRS061I section 10/19.1). */
bool spi1_miso_level(void);

/* Blocking. Waits for the final byte to finish shifting out (SPI1->SR BSY) before
 * returning -- deasserting a GPIO chip-select before that finishes clips the transfer. */
void spi1_write(const uint8_t *data, size_t len);

/* Full-duplex: sends `len` bytes from `tx`, writes what comes back into `rx`. Either
 * may be NULL (tx NULL sends 0xFF filler; rx NULL discards what comes back). */
void spi1_transfer(const uint8_t *tx, uint8_t *rx, size_t len);
