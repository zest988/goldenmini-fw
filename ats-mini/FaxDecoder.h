#ifndef FAX_DECODER_H
#define FAX_DECODER_H

#include <stdint.h>
#include <stddef.h>

// HF weather fax (IOC 576) receiver: start/stop tones, phasing, image lines.
// Feed 12 kHz audio; finished lines arrive as WIDTH grey pixels.
class FaxDecoder
{
public:
  static constexpr int WIDTH = 640;
  enum State { IDLE, PHASING, IMAGE, STOPPED };
  typedef void (*LineCb)(const uint8_t *px, void *ctx);
  typedef void (*EventCb)(int state, void *ctx);

  explicit FaxDecoder(int sampleRate);
  ~FaxDecoder();
  bool ok() const { return buf != nullptr; }
  void onLine(LineCb l, void *ctx) { lineCb = l; ctx_ = ctx; }
  void onState(EventCb e) { stateCb = e; }
  void process(const int16_t *x, size_t n);

  void setAuto(bool a) { autoMode = a; }
  bool isAuto() const { return autoMode; }
  void setLpm(int l) { lpm = l; }
  int getLpm() const { return lpm; }
  void start();            // receive now without start tone
  void stop();
  State state() const { return st; }
  int lines() const { return nLines; }
  // 0..1: share of the audio energy that sits inside the fax band (1500-2300 Hz)
  float tuning() const { return tune; }

private:
  void setState(State s);
  void tones(float f);
  void drain();
  void emit(const uint8_t *px);
  void align();

  int fs;
  int lpm = 120;
  bool autoMode = true;
  State st = IDLE;
  // Discriminator around 1900 Hz
  float ph = 0, dph, b0, b1, b2, a1, a2, zi[4] = {0}, zq[4] = {0}, pi = 0, pq = 0;
  // Tone detection on the discriminator output (100 ms blocks)
  float *blk = nullptr; int blkN = 0, blkLen;
  int startHeld = 0, stopHeld = 0;
  bool phaseStarted = false;
  // Tuning measure from the raw audio
  float inBand = 0, total = 1, tune = 0;
  float lp1 = 0, lp2 = 0;
  // Line assembly
  float *buf = nullptr; int bufLen = 0, bufMax;
  double frac = 0;
  uint8_t px[WIDTH];
  uint8_t (*phase)[WIDTH] = nullptr; int nPhase = 0;
  int shift = 0, nLines = 0;
  LineCb lineCb = nullptr;
  EventCb stateCb = nullptr;
  void *ctx_ = nullptr;
};

#endif
