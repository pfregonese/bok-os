#pragma once

#include <stddef.h>
#include <stdint.h>

/*
 * SPI2 ("bus D" in the official firmware's naming -- shared by display/NFC/SD on real
 * hardware, though Bok OS only drives the display on it so far). SCK=PD1, MOSI=PB15, both
 * AF5 -- confirmed against furi_hal_spi_config.c, see docs/HARDWARE.md. MISO (PC2) isn't
 * configured here since nothing on this bus is read yet; revisit when SD/NFC land.
 *
 * ~4MHz, mode 0 (CPOL=0, CPHA=0) -- matches the display's own confirmed timing
 * requirements (see kernel/display.c). Software NSS: every device on this bus uses a
 * plain GPIO chip-select, not SPI2's hardware NSS pin.
 */
void spi2_init(void);

/* Blocking. Waits for the final byte to finish shifting out (SPI2->SR BSY) before
 * returning -- deasserting a GPIO chip-select before that finishes clips the transfer. */
void spi2_write(const uint8_t *data, size_t len);
