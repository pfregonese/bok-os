#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Just enough string building for a UI with no C library. Each appends to a NUL-terminated
 * buffer; callers size their buffers for the worst case. */
void str_add(char *dst, const char *src);
void str_add_n(char *dst, const char *src, int max);
void str_add_int(char *dst, int value);
void str_add_02(char *dst, int value); /* zero-padded to two digits */
void str_add_hex2(char *dst, uint8_t value);
void str_add_hex(char *dst, uint32_t value, int digits); /* an even number of digits */
bool str_equal(const char *a, const char *b);
int str_order(const char *a, const char *b); /* <0, 0 or >0, ignoring upper/lower case */
