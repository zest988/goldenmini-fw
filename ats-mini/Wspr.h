#ifndef WSPR_H
#define WSPR_H

#include <stdint.h>

struct WsprSpot
{
  float snr;          // dB in 2500 Hz bandwidth
  float dt;           // seconds, relative to the nominal start (1 s after the even minute)
  float freq;         // audio frequency of the signal centre, Hz
  int drift;          // Hz over the transmission
  char message[32];   // "CALL GRID dBm"
};

// Decodes one WSPR slot. audio holds at least 114 s of mono samples that
// start exactly on the even UTC minute. Returns the number of spots written,
// or -1 if memory could not be allocated.
int wsprDecode(const int16_t *audio, uint32_t count, int sampleRate, WsprSpot *spots, int maxSpots);

// Called regularly during the long decode so the caller can yield the CPU.
extern void (*wsprYield)();

#endif
