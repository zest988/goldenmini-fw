#ifndef SSTV_DECODER_H
#define SSTV_DECODER_H

#include <stdint.h>
#include <stddef.h>

// SSTV receiver: Martin M1/M2 and Scottie S1/S2 with VIS auto-start.
// Feed 12 kHz audio; finished lines arrive as 320 RGB565 pixels.
class SstvDecoder
{
public:
  static constexpr int WIDTH = 320, HEIGHT = 256;
  typedef void (*LineCb)(int line, const uint16_t *rgb565, void *ctx);
  typedef void (*StartCb)(const char *modeName, void *ctx);
  typedef void (*DoneCb)(void *ctx);

  explicit SstvDecoder(int sampleRate);
  ~SstvDecoder();
  bool ok() const { return ring != nullptr; }
  void onStart(StartCb s, void *ctx) { startCb = s; cbCtx = ctx; }
  void onLine(LineCb l) { lineCb = l; }
  void onDone(DoneCb d) { doneCb = d; }
  void process(const int16_t *x, size_t n);
  // Start an image now without waiting for VIS (vis = 44, 40, 60 or 56)
  void forceStart(int vis);
  void stop();
  bool receiving() const { return mode != nullptr; }
  int line() const { return curLine; }
  const char *modeName() const;
  int lastVis() const { return visSeen; }

  struct Mode { int vis; const char *name; bool scottie; float scanMs; };

private:
  float sample(int64_t idx) const;
  void visWindow(float f, int64_t idx);
  void begin(const Mode *m, int64_t startIdx);
  void render();
  float lineMs() const;

  int fs;
  // FM discriminator
  float ph = 0, dph, b0, b1, b2, a1, a2, zi[4] = {0}, zq[4] = {0}, pi = 0, pq = 0;
  // Frequency history
  static constexpr int RING = 16384;
  float *ring = nullptr;
  int64_t written = 0;
  // VIS detector
  float winAcc = 0; int winN = 0, winLen;
  int stage = 0, leaderRun = 0, lowRun = 0;
  int64_t lowStart = 0, bitsStart = 0;
  int visSeen = -1;
  // Image
  const Mode *mode = nullptr;
  double t0 = 0, corr = 0;
  int curLine = 0;
  uint16_t rowBuf[WIDTH];
  uint8_t rgb[3][WIDTH];
  LineCb lineCb = nullptr;
  StartCb startCb = nullptr;
  DoneCb doneCb = nullptr;
  void *cbCtx = nullptr;
};

#endif
