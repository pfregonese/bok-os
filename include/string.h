#ifndef BOKOS_STRING_H
#define BOKOS_STRING_H

/* Declarations for the <string.h> functions kernel/libc_shim.c implements. Having our own
 * header means the build needs only a freestanding compiler: Homebrew's arm-none-eabi-gcc
 * ships without newlib, so it has no <string.h> of its own. */

#include <stddef.h>

void *memcpy(void *dest, const void *src, size_t n);
void *memset(void *dest, int c, size_t n);
int memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
char *strchr(const char *s, int c);

#endif
