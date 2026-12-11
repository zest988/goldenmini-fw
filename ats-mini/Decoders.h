#ifndef DECODERS_H
#define DECODERS_H

#include <Arduino.h>

// Digital mode decoders that run on the radio from the GPIO11 audio:
// FT8 and FT4 (ft8_lib), and WSPR.
enum DecoderMode { DEC_OFF = 0, DEC_FT8, DEC_FT4, DEC_WSPR };

// Main loop only.
void decoderSetMode(const char *name);   // "off", "ft8", "ft4", "wspr"
bool decoderTick();                      // publishes results; returns redraw
const char *decoderStatusJson();         // small JSON object for the status message
int decoderMode();

// JSON array with the most recent decodes, newest last.
String decoderHistoryJson();

// Recent decodes for the radio's own screen
struct DecodeRow
{
  char ts[7];        // hhmmss UTC of the slot
  uint8_t mode;      // DEC_FT8 / DEC_FT4 / DEC_WSPR
  int8_t snr;
  uint16_t df;       // audio Hz
  char msg[36];
};
int decoderRows(DecodeRow *out, int max);   // newest first
uint32_t decoderSeq();                       // changes when rows or slot state change
int decoderProgress();                       // 0..100 of the current slot
int decoderLastCount();                      // decodes in the last slot, -1 if none yet
bool decoderBusy();

#endif
