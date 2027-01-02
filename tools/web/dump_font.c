/* Prints every character as the device draws it in bold: code, advance, then 9 rows. */
#include "canvas.h"
#include <stdio.h>
int main(void) {
  for (int c = 32; c < 127; c++) {
    char s[2] = {(char)c, 0};
    canvas_clear();
    text_bold(0, 0, s, Black);
    printf("%d %d", c, text_width(s) + 2);
    for (int y = 0; y < 9; y++) {
      putchar(' ');
      for (int x = 0; x < 8; x++) putchar(canvas_buffer()[y / 8 * 128 + x] >> (y % 8) & 1 ? '#' : '.');
    }
    putchar('\n');
  }
}
