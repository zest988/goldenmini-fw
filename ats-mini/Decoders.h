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

#endif
