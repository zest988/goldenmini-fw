// SSTV decoder (Martin M1/M2, Scottie S1/S2) for the radio's screen.
// Same method as the browser decoder in web/rx.html: FM discriminator,
// VIS from 10 ms windows, per-line sync tracking, pixel averaging.

#include "SstvDecoder.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static const SstvDecoder::Mode MODES[] =
{
  { 44, "Martin M1",  false, 146.432f },
  { 40, "Martin M2",  false,  73.216f },
  { 60, "Scottie S1", true,  138.240f },
  { 56, "Scottie S2", true,   88.064f },
};

static const SstvDecoder::Mode *findMode(int vis)
{
  for(const auto &m : MODES) if(m.vis == vis) return &m;
  return nullptr;
}

SstvDecoder::SstvDecoder(int sampleRate) : fs(sampleRate)
{
  ring = (float *)malloc(sizeof(float) * RING);
  if(ring) for(int i = 0; i < RING; i++) ring[i] = 1500;
  // Mix at 1700 Hz, two cascaded 950 Hz Butterworth sections on I and Q
  dph = 2.0f * (float)M_PI * 1700.0f / fs;
  float w = tanf((float)M_PI * 950.0f / fs), q = 0.70710678f, n = 1 / (1 + w / q + w * w);
  b0 = w * w * n; b1 = 2 * b0; b2 = b0; a1 = 2 * (w * w - 1) * n; a2 = (1 - w / q + w * w) * n;
  winLen = fs / 100;
}

SstvDecoder::~SstvDecoder() { free(ring); }

const char *SstvDecoder::modeName() const { return mode ? mode->name : ""; }

float SstvDecoder::sample(int64_t idx) const
{
  if(idx < written - RING || idx >= written || idx < 0) return 1500;
  return ring[idx % RING];
}

float SstvDecoder::lineMs() const
{
  return mode->scottie ? 3 * mode->scanMs + 3 * 1.5f + 9.0f
                       : 4.862f + 0.572f + 3 * (mode->scanMs + 0.572f);
}

void SstvDecoder::process(const int16_t *x, size_t n)
{
  if(!ring) return;
  const float k = fs / (2.0f * (float)M_PI);
  for(size_t s = 0; s < n; s++)
  {
    float v = x[s] / 32768.0f;
    ph += dph;
    if(ph > 6.2831853f) ph -= 6.2831853f;
    float ii = v * cosf(ph), qq = -v * sinf(ph);
    // Two biquads each for I and Q
    float y;
    y = b0 * ii + zi[0]; zi[0] = b1 * ii - a1 * y + zi[1]; zi[1] = b2 * ii - a2 * y; ii = y;
    y = b0 * ii + zi[2]; zi[2] = b1 * ii - a1 * y + zi[3]; zi[3] = b2 * ii - a2 * y; ii = y;
    y = b0 * qq + zq[0]; zq[0] = b1 * qq - a1 * y + zq[1]; zq[1] = b2 * qq - a2 * y; qq = y;
    y = b0 * qq + zq[2]; zq[2] = b1 * qq - a1 * y + zq[3]; zq[3] = b2 * qq - a2 * y; qq = y;
    float re = ii * pi + qq * pq, im = qq * pi - ii * pq;
    pi = ii; pq = qq;
    float f = 1700.0f + atan2f(im, re) * k;
    ring[written % RING] = f;
    written++;

    if(!mode)
    {
      winAcc += f;
      if(++winN == winLen) { visWindow(winAcc / winLen, written - 1); winAcc = 0; winN = 0; }
    }
  }
  if(mode) render();
}

void SstvDecoder::visWindow(float f, int64_t idx)
{
  auto near = [](float a, float b, float tol) { return fabsf(a - b) < tol; };
  if(stage == 0)
  {
    leaderRun = near(f, 1900, 90) ? leaderRun + 1 : 0;
    if(leaderRun >= 20) { stage = 1; lowRun = 0; }
  }
  else if(stage == 1)
  {
    if(near(f, 1200, 45)) { if(!lowRun) lowStart = idx - fs / 200; lowRun++; }
    else if(near(f, 1900, 90)) { if(lowRun >= 4) { stage = 0; leaderRun = 0; } lowRun = 0; }
    else if(lowRun >= 2 && lowRun <= 4) { stage = 2; bitsStart = lowStart + (int64_t)(fs * 0.030f); }
    else { stage = 0; leaderRun = 0; lowRun = 0; }
    if(lowRun > 5) { stage = 0; leaderRun = 0; lowRun = 0; }
  }
  if(stage == 2)
  {
    int64_t end = bitsStart + (int64_t)(fs * 0.270f);
    if(written < end + 10) return;
    int code = 0, ones = 0;
    for(int b = 0; b < 8; b++)
    {
      int64_t s0 = bitsStart + (int64_t)(fs * (0.030f * b + 0.008f));
      int64_t s1 = s0 + (int64_t)(fs * 0.014f);
      float a = 0;
      for(int64_t k = s0; k < s1; k++) a += sample(k);
      a /= (float)(s1 - s0);
      int bit = a < 1200 ? 1 : 0;
      ones += bit;
      if(b < 7) code |= bit << b;
    }
    stage = 0; leaderRun = 0;
    visSeen = code;
    const Mode *m = (ones % 2 == 0) ? findMode(code) : nullptr;
    if(m) begin(m, end);
  }
}

void SstvDecoder::forceStart(int vis)
{
  const Mode *m = findMode(vis);
  if(m) begin(m, written);
}

void SstvDecoder::stop()
{
  if(mode && doneCb) doneCb(cbCtx);
  mode = nullptr;
  stage = 0; leaderRun = 0;
}

void SstvDecoder::begin(const Mode *m, int64_t startIdx)
{
  mode = m;
  curLine = 0;
  corr = 0;
  t0 = (double)startIdx + (m->scottie ? fs * 0.009 : 0);
  memset(rgb, 0, sizeof(rgb));
  if(startCb) startCb(m->name, cbCtx);
}

void SstvDecoder::render()
{
  const double ms = fs / 1000.0;
  const double L = lineMs() * ms;
  while(mode && curLine < HEIGHT)
  {
    double ls = t0 + curLine * L + corr;
    if(written < (int64_t)(ls + L + 12 * ms)) return;
    // Stop if the audio we need has already left the history ring
    if((int64_t)ls < written - RING) { curLine++; continue; }

    // Sync tracking: Martin sync starts the line, Scottie sync precedes red
    double syncAt = mode->scottie ? ls + (1.5 + mode->scanMs + 1.5 + mode->scanMs) * ms : ls;
    double sw = (mode->scottie ? 9.0 : 4.862) * ms;
    double best = 0, bestV = 1e9;
    for(double d = -3 * ms; d <= 3 * ms; d += 0.25 * ms)
    {
      float a = 0; int c = 0;
      for(double k = syncAt + d; k < syncAt + d + sw; k += 2) { a += sample((int64_t)k); c++; }
      a /= c;
      if(a < bestV) { bestV = a; best = d; }
    }
    if(bestV < 1350 && curLine > 0) corr += 0.25 * best;

    struct { int ch; double start; } chans[3];
    if(!mode->scottie)
    {
      chans[0] = { 1, ls + (4.862 + 0.572) * ms };
      chans[1] = { 2, ls + (4.862 + 0.572 * 2 + mode->scanMs) * ms };
      chans[2] = { 0, ls + (4.862 + 0.572 * 3 + 2 * mode->scanMs) * ms };
    }
    else
    {
      chans[0] = { 1, ls + 1.5 * ms };
      chans[1] = { 2, ls + (1.5 * 2 + mode->scanMs) * ms };
      chans[2] = { 0, ls + (1.5 * 2 + mode->scanMs * 2 + 9 + 1.5) * ms };
    }
    double px = mode->scanMs * ms / WIDTH;
    for(auto &c : chans)
      for(int x = 0; x < WIDTH; x++)
      {
        double a0 = c.start + x * px, a1e = a0 + px;
        float a = 0; int cnt = 0;
        for(int64_t k = (int64_t)floor(a0); k < a1e; k++) { a += sample(k); cnt++; }
        float v = cnt ? (a / cnt - 1500.0f) / 800.0f * 255.0f : 0;
        rgb[c.ch][x] = v < 0 ? 0 : v > 255 ? 255 : (uint8_t)v;
      }
    for(int x = 0; x < WIDTH; x++)
      rowBuf[x] = ((rgb[0][x] & 0xF8) << 8) | ((rgb[1][x] & 0xFC) << 3) | (rgb[2][x] >> 3);
    if(lineCb) lineCb(curLine, rowBuf, cbCtx);
    curLine++;
  }
  if(mode && curLine >= HEIGHT)
  {
    mode = nullptr;
    stage = 0; leaderRun = 0;
    if(doneCb) doneCb(cbCtx);
  }
}
