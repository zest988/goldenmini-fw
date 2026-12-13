#ifndef SCREEN_SPECTRUM_H
#define SCREEN_SPECTRUM_H

#include <stdint.h>

// Audio spectrum and waterfall of the GPIO11 receiver audio for the radio's
// own display. 512-point FFT at 12 kHz: 256 bins of 23.4 Hz (0..6 kHz).
static constexpr int SPEC_BINS = 256;
static constexpr int SPEC_ROWS = 64;

// Main loop: turn the analysis on or off (holds GPIO11 capture while on).
void specEnable(bool on);
bool specEnabled();

// Main loop: computes new rows from fresh audio. Returns true when the
// waterfall changed and the screen should be redrawn.
bool specTick();

// Draw waterfall (and spectrum trace on top if traceH > 0) into the screen
// sprite, showing audio 0..maxHz across w pixels.
void specDraw(int x, int y, int w, int h, int traceH, int maxHz);

// Average level (0..1 of the display range) of the smoothed spectrum between two audio frequencies
float specLevel(int loHz, int hiHz);

#endif
