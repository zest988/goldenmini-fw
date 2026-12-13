// WEFAX decoder for the radio's screen. Same method as the browser decoder
// in web/rx.html: FM discriminator at 1900 Hz, Goertzel start (300 Hz) and
// stop (450 Hz) tone detection, phasing-pulse alignment.

#include "FaxDecoder.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

FaxDecoder::FaxDecoder(int sampleRate) : fs(sampleRate)
{
  dph = 2.0f * (float)M_PI * 1900.0f / fs;
  float w = tanf((float)M_PI * 700.0f / fs), q = 0.70710678f, n = 1 / (1 + w / q + w * w);
  b0 = w * w * n; b1 = 2 * b0; b2 = b0; a1 = 2 * (w * w - 1) * n; a2 = (1 - w / q + w * w) * n;
  blkLen = fs / 10;
  blk = (float *)malloc(sizeof(float) * blkLen);
  bufMax = fs * 2 + 16;      // two lines at 60 LPM
  buf = (float *)malloc(sizeof(float) * bufMax);
  phase = (uint8_t (*)[WIDTH])malloc(40 * WIDTH);
  if(!blk || !phase) { free(buf); buf = nullptr; }
}

FaxDecoder::~FaxDecoder() { free(blk); free(buf); free(phase); }

void FaxDecoder::setState(State s)
{
  st = s;
  if(stateCb) stateCb(s, ctx_);
}

void FaxDecoder::start()
{
  bufLen = 0; frac = 0; nLines = 0; shift = 0; nPhase = 0; phaseStarted = false;
  setState(IMAGE);
}

void FaxDecoder::stop()
{
  if(st == IMAGE || st == PHASING) setState(STOPPED);
}

void FaxDecoder::process(const int16_t *x, size_t n)
{
  if(!buf) return;
  const float k = fs / (2.0f * (float)M_PI);
  for(size_t s = 0; s < n; s++)
  {
    float v = x[s] / 32768.0f;
    // Tuning: energy above ~1.3 kHz vs. total (simple one-pole splits)
    lp1 += (v - lp1) * 0.45f;          // ~1.3 kHz low-pass
    float hi = v - lp1;
    lp2 += (hi - lp2) * 0.6f;
    inBand = inBand * 0.9995f + hi * hi * 0.0005f;
    total = total * 0.9995f + v * v * 0.0005f;

    ph += dph;
    if(ph > 6.2831853f) ph -= 6.2831853f;
    float ii = v * cosf(ph), qq = -v * sinf(ph), y;
    y = b0 * ii + zi[0]; zi[0] = b1 * ii - a1 * y + zi[1]; zi[1] = b2 * ii - a2 * y; ii = y;
    y = b0 * ii + zi[2]; zi[2] = b1 * ii - a1 * y + zi[3]; zi[3] = b2 * ii - a2 * y; ii = y;
    y = b0 * qq + zq[0]; zq[0] = b1 * qq - a1 * y + zq[1]; zq[1] = b2 * qq - a2 * y; qq = y;
    y = b0 * qq + zq[2]; zq[2] = b1 * qq - a1 * y + zq[3]; zq[3] = b2 * qq - a2 * y; qq = y;
    float re = ii * pi + qq * pq, im = qq * pi - ii * pq;
    pi = ii; pq = qq;
    float f = 1900.0f + atan2f(im, re) * k;
    tones(f);
    if(st == PHASING || st == IMAGE)
    {
      if(bufLen < bufMax) buf[bufLen++] = f;
      if(bufLen >= bufMax - 1) drain();
    }
  }
  tune = total > 1e-9f ? fminf(1.0f, inBand / total) : 0;
  if(st == PHASING || st == IMAGE) drain();
}

void FaxDecoder::tones(float f)
{
  blk[blkN++] = f - 1900.0f;
  if(blkN < blkLen) return;
  blkN = 0;
  auto goertzel = [&](float hz) {
    float w = 2.0f * (float)M_PI * hz / fs, c = 2.0f * cosf(w), s1 = 0, s2 = 0;
    for(int i = 0; i < blkLen; i++) { float s = blk[i] + c * s1 - s2; s2 = s1; s1 = s; }
    return s1 * s1 + s2 * s2 - c * s1 * s2;
  };
  float e = 0;
  for(int i = 0; i < blkLen; i++) e += blk[i] * blk[i];
  e *= blkLen;
  float r3 = goertzel(300) / (e + 1e-9f), r4 = goertzel(450) / (e + 1e-9f);
  startHeld = r3 > 0.18f ? startHeld + 1 : 0;
  stopHeld = r4 > 0.18f ? stopHeld + 1 : 0;

  if(autoMode && startHeld == 15 && st != PHASING)
  {
    bufLen = 0; frac = 0; nLines = 0; shift = 0; nPhase = 0; phaseStarted = false;
    setState(PHASING);
  }
  if(st == PHASING && startHeld == 0 && !phaseStarted) { phaseStarted = true; nPhase = 0; }
  if(stopHeld == 15 && (st == IMAGE || st == PHASING)) setState(STOPPED);
}

void FaxDecoder::drain()
{
  double spl = fs * 60.0 / lpm;
  while(bufLen >= (int)spl + 2)
  {
    for(int x = 0; x < WIDTH; x++)
    {
      double a0 = frac + x * spl / WIDTH, a1e = frac + (x + 1) * spl / WIDTH;
      float a = 0; int c = 0;
      for(int k = (int)a0; k < a1e && k < bufLen; k++) { a += buf[k]; c++; }
      float v = c ? (a / c - 1500.0f) / 800.0f * 255.0f : 0;
      px[x] = v < 0 ? 0 : v > 255 ? 255 : (uint8_t)v;
    }
    // Consume one line, carrying the fractional sample position
    double end = frac + spl;
    int whole = (int)end;
    frac = end - whole;
    memmove(buf, buf + whole, sizeof(float) * (bufLen - whole));
    bufLen -= whole;

    if(st == PHASING)
    {
      if(nPhase < 40) memcpy(phase[nPhase++], px, WIDTH);
      if((phaseStarted && nPhase >= 20) || nPhase >= 40)
      {
        align();
        setState(IMAGE);
      }
      continue;
    }
    emit(px);
  }
}

void FaxDecoder::align()
{
  // Phasing lines carry a short pulse at the line start: find it by column contrast
  static float col[WIDTH];
  memset(col, 0, sizeof(col));
  for(int l = 0; l < nPhase; l++) for(int x = 0; x < WIDTH; x++) col[x] += phase[l][x];
  float mean = 0;
  for(int x = 0; x < WIDTH; x++) mean += col[x];
  mean /= WIDTH;
  int w = WIDTH / 20, best = 0;
  float bv = -1;
  for(int x = 0; x < WIDTH; x++)
  {
    float s = 0;
    for(int k = 0; k < w; k++) s += col[(x + k) % WIDTH];
    float d = fabsf(s / w - mean);
    if(d > bv) { bv = d; best = x; }
  }
  shift = best;
}

void FaxDecoder::emit(const uint8_t *p)
{
  static uint8_t out[WIDTH];
  for(int x = 0; x < WIDTH; x++) out[x] = p[(x + shift) % WIDTH];
  nLines++;
  if(lineCb) lineCb(out, ctx_);
}
