#ifndef AUDIO_CAPTURE_H
#define AUDIO_CAPTURE_H

#include <stdint.h>
#include <stddef.h>

// Receiver audio sampled on GPIO11 (ADC2 channel 0) at a fixed 12 kHz.
// Samples go to a PSRAM ring that several readers (web stream, decoders)
// follow independently with their own cursors.
static constexpr uint32_t AUDIO_RATE = 12000;
static constexpr int AUDIO_PIN = 11;
static constexpr uint32_t AUDIO_RING_BITS = 19;                 // 524288 samples, about 43.7 s
static constexpr uint32_t AUDIO_RING_SIZE = 1u << AUDIO_RING_BITS;

struct AudioStats
{
  uint32_t written;     // Total samples written (sample index of the next sample)
  uint32_t errors;      // Failed ADC reads
  uint32_t missed;      // Timer ticks missed by the sampling task
  uint16_t adcMin;      // Raw ADC range over the last stats window
  uint16_t adcMax;
  float rmsDbfs;        // RMS level over the last stats window
  bool running;
  bool available;       // False if GPIO11 could not be set up as an ADC input
};

// Reference counted: capture runs while at least one user holds it.
bool audioCaptureAcquire();
void audioCaptureRelease();
bool audioCaptureRunning();

// Index of the next sample to be written. Wraps after about 4 days.
uint32_t audioWritePos();

// Copies samples starting at pos into dst and advances pos. If pos has
// fallen out of the ring, it jumps forward and the gap is reported in *lost.
size_t audioRead(uint32_t &pos, int16_t *dst, size_t maxSamples, uint32_t *lost = nullptr);

// Monotonic time (esp_timer, microseconds) at which sample index was taken.
int64_t audioSampleTimeUs(uint32_t index);

// Sample index taken at the given esp_timer time (may be in the future).
uint32_t audioSampleAt(int64_t timeUs);

AudioStats audioStats();

#endif
