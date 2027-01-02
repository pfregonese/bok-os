#pragma once
#include <stdbool.h>
#include <stdint.h>

/* The part of ISO/IEC 14443-3 type A that gets a card to tell you its ID. Pure logic: the
 * radio is passed in, so tools/test can run it against pretend cards. */

typedef struct {
  uint8_t uid[10];
  uint8_t uid_len; /* 4, 7 or 10 */
  uint8_t atqa[2]; /* in the order received: low byte first */
  uint8_t sak;
} NfcCard;

typedef enum {
  CardNone,     /* nothing answered */
  CardSeveral,  /* more than one card answered at once */
  CardUnstable, /* something answered, but not cleanly */
  CardFound,
} CardResult;

#define NFC_RX_COLLISION (-2)

typedef struct {
  /* Wakes every card in the field, including ones told to halt. Returns bytes of ATQA
   * received, 0 for silence, or NFC_RX_COLLISION. */
  int (*wake)(uint8_t *rx, int max);
  /* Sends whole bytes and returns how many came back, 0 for silence, or NFC_RX_COLLISION.
   * `anticollision` marks the frames in which several cards may answer together. */
  int (*exchange)(const uint8_t *tx, int len, bool anticollision, uint8_t *rx, int max);
  /* Sends and receives exactly these bits, lowest bit of each byte first, with parity bits
   * included as ordinary bits: encrypted cards scramble those too. Returns how many bits came
   * back, 0 for silence. */
  int (*bits)(const uint8_t *tx, int tx_bits, uint8_t *rx, int max_bits, uint32_t timeout_us);
} NfcRadio;

/* Wakes a card, reads its ID and leaves it selected, ready for commands. */
CardResult iso14443a_select(const NfcRadio *radio, NfcCard *out);
/* The same, then puts it back to rest. */
CardResult iso14443a_read_card(const NfcRadio *radio, NfcCard *out);

/* What kind of card the SAK and ATQA suggest. Several products share the same answers, so this
 * names a family rather than claiming an exact model. */
const char *iso14443a_describe(const NfcCard *card);
/* Phones and bank cards make up a new ID each time they are read. */
bool iso14443a_random_id(const NfcCard *card);

uint16_t iso14443a_crc(const uint8_t *data, int len);
