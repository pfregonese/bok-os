/*
 * Freestanding builds (-nostdlib, no libc linked) don't get <string.h> for free, but
 * FatFs calls a handful of its functions unconditionally. Rather than link in a real C
 * library just for five functions, or tell the compiler to blindly trust its __builtin_*
 * versions, these are written out plainly -- small enough that doing it ourselves is
 * clearer than negotiating with the build system about where libc comes from.
 */

#include <stddef.h>

void *memcpy(void *dst, const void *src, size_t n) {
  unsigned char *d = (unsigned char *)dst;
  const unsigned char *s = (const unsigned char *)src;
  for (size_t i = 0; i < n; i++) {
    d[i] = s[i];
  }
  return dst;
}

void *memset(void *dst, int value, size_t n) {
  unsigned char *d = (unsigned char *)dst;
  for (size_t i = 0; i < n; i++) {
    d[i] = (unsigned char)value;
  }
  return dst;
}

int memcmp(const void *a, const void *b, size_t n) {
  const unsigned char *pa = (const unsigned char *)a;
  const unsigned char *pb = (const unsigned char *)b;
  for (size_t i = 0; i < n; i++) {
    if (pa[i] != pb[i]) {
      return (int)pa[i] - (int)pb[i];
    }
  }
  return 0;
}

size_t strlen(const char *s) {
  size_t n = 0;
  while (s[n] != '\0') {
    n++;
  }
  return n;
}

char *strchr(const char *s, int c) {
  while (*s != '\0') {
    if (*s == (char)c) {
      return (char *)s;
    }
    s++;
  }
  return (c == '\0') ? (char *)s : NULL;
}
