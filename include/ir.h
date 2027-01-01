#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Infrared. TX: 38kHz carrier on TIM1 CH3N (PB9). RX: the demodulating receiver on PA0 (idles
 * high, low while it sees a carrier), timed edge by edge from its interrupt. A signal is a
 * list of microsecond durations: mark, space, mark, ... */
#define IR_MAX_EDGES 400

typedef struct {
  uint16_t count;
  uint16_t us[IR_MAX_EDGES];
} IrSignal;

void ir_init(void);
void ir_capture_start(void);
void ir_capture_stop(void);
/* True once a whole burst has arrived (20ms of silence); copies it and re-arms. */
bool ir_capture_take(IrSignal *out);
/* Blocks for the length of the signal. */
void ir_send(const IrSignal *signal);

/* Pure decoding (kernel/ir_decode.c): fills `text` (at least 24 bytes) with a short
 * description, "NEC 04 08" or "Raw, 68 edges". */
void ir_describe(const IrSignal *signal, char *text);
