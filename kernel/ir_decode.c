#include "ir.h"
#include "str.h"

static bool near(uint32_t v, uint32_t target) {
  return v > target - target / 4U && v < target + target / 4U;
}

/* NEC and Samsung share a layout: lead-in, then 32 bits LSB first, each a ~560us mark
 * followed by a short (0) or long (1) space. */
static bool decode32(const IrSignal *s, uint32_t lead_mark, uint32_t lead_space, uint32_t *out) {
  if (s->count < 67 || !near(s->us[0], lead_mark) || !near(s->us[1], lead_space)) {
    return false;
  }
  uint32_t bits = 0;
  for (int i = 0; i < 32; i++) {
    uint32_t space = s->us[3 + i * 2];
    if (space > 2500U) {
      return false;
    }
    if (space > 1100U) {
      bits |= 1UL << i;
    }
  }
  *out = bits;
  return true;
}

void ir_describe(const IrSignal *s, char *text) {
  uint32_t v;
  text[0] = '\0';
  if (decode32(s, 9000, 4500, &v)) {
    str_add(text, "NEC ");
  } else if (decode32(s, 4500, 4500, &v)) {
    str_add(text, "Samsung ");
  } else {
    str_add(text, s->count < 45 && near(s->us[0], 2400) ? "Sony, " : "Raw, ");
    str_add_int(text, s->count);
    str_add(text, " edges");
    return;
  }
  str_add_hex2(text, (uint8_t)v);
  str_add(text, " ");
  str_add_hex2(text, (uint8_t)(v >> 16));
}
