#include "str.h"
#include <string.h>

void str_add_n(char *dst, const char *src, int max) {
  dst += strlen(dst);
  while (*src && max-- > 0) {
    *dst++ = *src++;
  }
  *dst = '\0';
}

void str_add(char *dst, const char *src) {
  str_add_n(dst, src, 0x7FFFFFFF);
}

void str_add_int(char *dst, int value) {
  char tmp[12];
  int i = 11;
  unsigned v = value < 0 ? 0U - (unsigned)value : (unsigned)value;
  tmp[i] = '\0';
  do {
    tmp[--i] = (char)('0' + v % 10U);
    v /= 10U;
  } while (v);
  if (value < 0) {
    tmp[--i] = '-';
  }
  str_add(dst, &tmp[i]);
}

void str_add_02(char *dst, int value) {
  if (value < 10) {
    str_add(dst, "0");
  }
  str_add_int(dst, value);
}

void str_add_hex2(char *dst, uint8_t value) {
  static const char digits[] = "0123456789ABCDEF";
  char s[3] = {digits[value >> 4], digits[value & 0xFU], '\0'};
  str_add(dst, s);
}
