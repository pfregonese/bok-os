/* Card selection as described by ISO/IEC 14443-3, type A. An ID of 4, 7 or 10 bytes is read
 * in one, two or three steps ("cascade levels") of four bytes each; a level that isn't the
 * last starts with the marker byte 0x88. Reads the ID only: nothing stored on the card. */
#include "iso14443a.h"
#include <string.h>

#define CASCADE_TAG 0x88U
#define SAK_MORE 0x04U /* the ID continues on the next level */

uint16_t iso14443a_crc(const uint8_t *data, int len) { /* CRC_A: start 0x6363, sent low byte first */
  uint16_t crc = 0x6363U;
  for (int i = 0; i < len; i++) {
    crc ^= data[i];
    for (int b = 0; b < 8; b++) {
      crc = (uint16_t)(crc & 1U ? crc >> 1 ^ 0x8408U : crc >> 1);
    }
  }
  return crc;
}

static void add_crc(uint8_t *frame, int len) {
  uint16_t crc = iso14443a_crc(frame, len);
  frame[len] = (uint8_t)crc;
  frame[len + 1] = (uint8_t)(crc >> 8);
}

CardResult iso14443a_select(const NfcRadio *radio, NfcCard *out) {
  static const uint8_t LEVEL[3] = {0x93, 0x95, 0x97};
  NfcCard card = {0};
  uint8_t rx[8];

  int n = radio->wake(rx, sizeof rx);
  if (n == 0) {
    return CardNone;
  }
  if (n == NFC_RX_COLLISION) {
    return CardSeveral;
  }
  if (n != 2) {
    return CardUnstable;
  }
  memcpy(card.atqa, rx, 2);

  for (int level = 0; level < 3; level++) {
    uint8_t tx[9] = {LEVEL[level], 0x20}; /* "everyone, say these four bytes" */
    n = radio->exchange(tx, 2, true, rx, sizeof rx);
    if (n == NFC_RX_COLLISION) {
      return CardSeveral;
    }
    if (n != 5 || (rx[0] ^ rx[1] ^ rx[2] ^ rx[3]) != rx[4]) {
      return CardUnstable;
    }
    uint8_t part[5];
    memcpy(part, rx, 5);

    tx[1] = 0x70; /* "the card with exactly these: you're selected" */
    memcpy(&tx[2], part, 5);
    add_crc(tx, 7);
    n = radio->exchange(tx, 9, false, rx, sizeof rx);
    if (n == NFC_RX_COLLISION) {
      return CardSeveral;
    }
    if (n != 3 || iso14443a_crc(rx, 1) != (rx[1] | (unsigned)rx[2] << 8)) {
      return CardUnstable;
    }
    card.sak = rx[0];

    bool more = (card.sak & SAK_MORE) != 0;
    if (more != (part[0] == CASCADE_TAG) || (more && level == 2)) {
      return CardUnstable;
    }
    int skip = more ? 1 : 0;
    memcpy(&card.uid[card.uid_len], &part[skip], (size_t)(4 - skip));
    card.uid_len = (uint8_t)(card.uid_len + 4 - skip);
    if (!more) {
      *out = card;
      return CardFound;
    }
  }
  return CardUnstable;
}

CardResult iso14443a_read_card(const NfcRadio *radio, NfcCard *out) {
  CardResult r = iso14443a_select(radio, out);
  if (r == CardFound) {
    uint8_t halt[4] = {0x50, 0x00}, rx[8]; /* rest until the next wake; it doesn't answer this */
    add_crc(halt, 2);
    radio->exchange(halt, 4, false, rx, sizeof rx);
  }
  return r;
}

const char *iso14443a_describe(const NfcCard *c) {
  switch (c->sak) {
  case 0x00:
    return "Tag or sticker"; /* Ultralight, NTAG and similar */
  case 0x08:
  case 0x88:
    return "MIFARE Classic 1K";
  case 0x09:
    return "MIFARE Mini";
  case 0x18:
    return "MIFARE Classic 4K";
  case 0x10:
  case 0x11:
    return "MIFARE Plus";
  default:
    /* Bit 6: speaks ISO 14443-4, as bank cards, passports, phones and DESFire do. */
    return c->sak & 0x20U ? "Smart card" : "Card";
  }
}

bool iso14443a_random_id(const NfcCard *c) {
  return c->uid_len == 4 && c->uid[0] == 0x08U;
}
