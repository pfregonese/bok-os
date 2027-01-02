#pragma once

#include <stdbool.h>
#include <stdint.h>

/*
 * CC1101 Sub-GHz transceiver driver -- SPI1 ("bus R"), CS=PD0, GDO0=PA1. Pin facts and
 * SPI1 bus/mode confirmed against the official firmware (furi_hal_resources.h,
 * furi_hal_spi_config.c); the SPI protocol and register/strobe addresses below are
 * confirmed directly against the TI CC1101 datasheet (SWRS061I), not assumed -- this is
 * an off-the-shelf, fully-documented chip, unlike the ST25R3916 (NFC) that's still ahead.
 *
 * Milestone 5's first observable step: reset the chip and read back its PARTNUM/VERSION
 * status registers over real SPI. PARTNUM is fixed at 0x00 for every CC1101; VERSION
 * varies by die revision, so it's reported rather than pass/fail-compared -- same
 * "show the real number, don't just say FAIL" discipline Milestone 4 settled on for
 * FRESULT codes.
 */

void cc1101_init(void);

/* Full reset via the SRES strobe, including the datasheet's required CSn/SO timing
 * (wait for SO low -- "crystal running" -- both before AND after the strobe, since SRES
 * needs the crystal to restart same as any other power-up). */
void cc1101_reset(void);

/* Chip status byte, same one returned by every SPI transaction -- STATE[2:0] in bits
 * 6:4, FIFO_BYTES_AVAILABLE[3:0] in bits 3:0 (Table 23, SWRS061I). SNOP (0x3D) is the
 * strobe datasheet recommends purely to sample this without side effects. */
uint8_t cc1101_read_status_byte(void);

/* out_partnum/out_version: PARTNUM (0x30) and VERSION (0x31) status registers --
 * accessed via the burst-read address form (0xF0/0xF1), the only way the datasheet
 * allows addresses 0x30-0x3D to mean "status register" rather than "command strobe".
 * Returns true if PARTNUM read back as the expected fixed value (0x00). */
bool cc1101_read_part_info(uint8_t *out_partnum, uint8_t *out_version);

/* Selects the antenna path for the band, tunes, calibrates and enters receive. RSSI is
 * meaningful about 1.2ms later. Receive only: Bok OS never transmits on Sub-GHz. */
void cc1101_tune(uint32_t khz);

/* Receives on/off-keyed remotes: the chip's raw "carrier on or off" output is timed edge by
 * edge by an interrupt. cc1101_reset() afterwards before using cc1101_tune() again. */
void cc1101_listen(uint32_t khz);
void cc1101_listen_stop(void);
/* The next finished stretch of carrier on or off. False when none are waiting. */
bool cc1101_next_pulse(bool *level, uint32_t *us);

/* Lowest-power state; the next chip-select wakes it. */
void cc1101_sleep(void);

/* Reads the RSSI status register and converts it to dBm using the exact procedure in
 * CC1101 datasheet section 17.3: treat the byte as unsigned 0-255 (RSSI_dec), then
 * RSSI_dBm = (RSSI_dec>=128 ? (RSSI_dec-256) : RSSI_dec)/2 - RSSI_offset, with
 * RSSI_offset=74 (Table 31 -- confirmed the same at both 433MHz and 868MHz, so it
 * doesn't depend on cc1101_set_frequency_433_92mhz() having been called with any
 * particular timing relative to this). The .5dB resolution the formula technically
 * supports is dropped (integer dBm only) -- Bok OS's font has no '.' glyph yet and the
 * display space for this first slice doesn't need that precision anyway. */
int cc1101_read_rssi_dbm(void);
