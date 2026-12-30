#include "icons.h"
#include "display.h"

/* SUBGHZ: antenna mast with two broadcast arcs
 * ...#....  ..###...  ...#....  .#####..  ...#....  #######.  ...#....  ..###...
 */
const Icon ICON_SUBGHZ = {0x10, 0x38, 0x10, 0x7C, 0x10, 0xFE, 0x10, 0x38};

/* IR: rays converging toward the bottom-right (a remote's beam)
 * #.......  .#..#...  ..#.#...  ...##...  ..#.#...  .#..#...  #....#..  ......#.
 */
const Icon ICON_IR = {0x80, 0x48, 0x28, 0x18, 0x28, 0x48, 0x84, 0x02};

/* NFC: a rounded card with a simple dot/wave pattern
 * .####...  #....#..  #.#.#.#.  #....#..  #.#.#.#.  #....#..  .####...  ........
 */
const Icon ICON_NFC = {0x78, 0x84, 0xAA, 0x84, 0xAA, 0x84, 0x78, 0x00};

/* FILES: a simple folder
 * ........  .###....  #######.  #......#  #......#  #......#  ########  ........
 */
const Icon ICON_FILES = {0x00, 0x70, 0xFE, 0x81, 0x81, 0x81, 0xFF, 0x00};

/* A single file -- a page with a folded top-right corner
 * .#####..  .#...##.  .#....#.  .#....#.  .#....#.  .#....#.  .######.  ........
 */
const Icon ICON_FILE_ENTRY = {0x7C, 0x46, 0x42, 0x42, 0x42, 0x42, 0x7E, 0x00};

/* ABOUT: a bold question mark
 * ..####..  .#...##.  .....##.  ....##..  ...##...  ...##...  ........  ...##...
 */
const Icon ICON_ABOUT = {0x3C, 0x66, 0x06, 0x0C, 0x18, 0x18, 0x00, 0x18};

/* SETTINGS: a small gear
 * ..#..#..  .#.##.#.  ##.##.##  #......#  #......#  ##.##.##  .#.##.#.  ..#..#..
 */
const Icon ICON_SETTINGS = {0x24, 0x5A, 0xBD, 0x81, 0x81, 0xBD, 0x5A, 0x24};

void icon_draw(int x, int y, const Icon *icon, int scale, bool ink) {
  for (int row = 0; row < ICON_SIZE; row++) {
    uint8_t bits = (*icon)[row];
    for (int col = 0; col < ICON_SIZE; col++) {
      if ((bits >> (ICON_SIZE - 1 - col)) & 0x1U) {
        display_fill_rect(x + col * scale, y + row * scale, scale, scale, ink);
      }
    }
  }
}
