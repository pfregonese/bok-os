#pragma once

#include "iso14443a.h"
#include <stdbool.h>
#include <stdint.h>

/*
 * ST25R3916 NFC reader -- the hardest driver in this project (RM says so in
 * docs/ROADMAP.md, and the real ISO14443-A anticollision/select sequence ahead of this
 * slice is a lot more involved than any protocol tackled so far). Pin/bus facts (CS=PE4,
 * SPI1 "bus R", mode 1/CPOL=0,CPHA=1, 8MHz) confirmed from the official firmware; the
 * chip's own SPI register-access protocol and IC_IDENTITY register are confirmed
 * directly against the real ST25R3916/7 datasheet (ST DS12484), not inferred.
 *
 * SPI header byte format (DS12484 Table 11, register space-A only -- space-B exists but
 * nothing here needs it yet): bits 7:6 = mode (00=write, 01=read, 11=direct command),
 * bits 5:0 = 6-bit register address (write/read) or command code (direct command, where
 * the full byte including the '11' prefix is given directly by the datasheet's command
 * table, e.g. 0xC0 for "Set default"). Unlike CC1101, there's no CSn/SO handshake to
 * wait for before the first byte -- DS12484 doesn't document one.
 */

void nfc_init(void);

/* "Set default" direct command (0xC0) -- puts the chip back into its power-up state:
 * stops all activity, resets every register to its default value, clears all collision
 * bits. The closest equivalent to CC1101's SRES, confirmed from DS12484 section 4.4.1. */
void nfc_reset(void);

/* IC_IDENTITY register (address 0x3F, read-only). Bits 7:3 are a fixed 5-bit chip-family
 * code -- 0b00101 for every ST25R3916/7 regardless of die revision (DS12484 Table 117);
 * bits 2:0 are the revision code, which does vary, so (like CC1101's VERSION) it's
 * reported rather than compared. Returns true if the family code matches. */
bool nfc_read_ic_identity(uint8_t *out_ic_identity);

/* Enables the oscillator+regulator and Rx path (Operation control register, 0x02),
 * waits for the oscillator-stable IRQ (Main interrupt register bit I_osc -- the Mode
 * register can only be written once this is set, DS12484 Table 22 footnote 1), selects
 * ISO14443A initiator (reader) mode (Mode register, 0x03), then issues "NFC initial
 * field ON" (0xC8) -- the chip's own built-in RF collision-avoidance + field-enable
 * sequence, not a hand-rolled one. Returns false if the oscillator never reports stable
 * within a generous timeout (chip not responding / not powered -- shouldn't happen given
 * nfc_read_ic_identity() already confirmed SPI communication works).
 *
 * Also sets up the antenna driver and receiver for this board and this kind of card; the
 * register values are the ones the official firmware uses for the same job. */
bool nfc_field_on_iso14443a(void);

/* Looks for one ISO14443A card and reads its ID. Takes a few milliseconds if there is no card
 * and under 50 if there is. */
CardResult nfc_read_card(NfcCard *out);

/* The chip as the card logic sees it: kernel/iso14443a.c and kernel/nfc_dump.c. */
extern const NfcRadio NFC_RADIO;
