#include <Arduino.h>
#include <algorithm>
#include "Common.h"
#include "ScreenSpectrum.h"
#include "AudioCapture.h"
#include "src/ft8/kiss_fftr.h"

#include <math.h>
#include <esp_heap_caps.h>

static bool enabled = false;
static uint32_t readPos = 0;
static kiss_fftr_cfg fftCfg = nullptr;
static float *window = nullptr;
static uint8_t (*rows)[SPEC_BINS] = nullptr;   // ring of waterfall rows, levels 0..255
static float trace[SPEC_BINS];                  // smoothed spectrum, dB
static int newest = 0;
static float floorDb = -90, topDb = -40;
static uint32_t lastRowMs = 0;

static constexpr int NFFT = 512;
static constexpr uint32_t ROW_MS = 150;   // redraw rate of the screen waterfall

static uint16_t palette[64];

static inline uint16_t rgb565(int r, int g, int b)
{
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

static void buildPalette()
{
  // Deep blue -> cyan -> white -> yellow -> red, like a classic SDR waterfall on a blue screen
  // Royal blue background with light-blue to white signals, like GOLDENRADIO
  static const uint8_t stops[][4] = {
    {  0,  20,  52, 160 }, { 22,  28,  70, 200 }, { 36,  70, 130, 235 },
    { 48, 150, 200, 255 }, { 56, 220, 238, 255 }, { 63, 255, 255, 255 } };
  for(int i = 0; i < 64; i++)
  {
    int s = 0;
    while(s < 4 && i > stops[s + 1][0]) s++;
    float t = (float)(i - stops[s][0]) / (stops[s + 1][0] - stops[s][0]);
    palette[i] = rgb565(stops[s][1] + t * (stops[s + 1][1] - stops[s][1]),
                        stops[s][2] + t * (stops[s + 1][2] - stops[s][2]),
                        stops[s][3] + t * (stops[s + 1][3] - stops[s][3]));
  }
}

static bool specSetup()
{
  if(fftCfg) return true;
  fftCfg = kiss_fftr_alloc(NFFT, 0, nullptr, nullptr);
  window = (float *)malloc(NFFT * sizeof(float));
  rows = (uint8_t (*)[SPEC_BINS])heap_caps_calloc(SPEC_ROWS, SPEC_BINS, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if(!fftCfg || !window || !rows) return false;
  for(int i = 0; i < NFFT; i++) window[i] = 0.5f - 0.5f * cosf(2 * (float)M_PI * i / (NFFT - 1));
  for(int i = 0; i < SPEC_BINS; i++) trace[i] = -100;
  buildPalette();
  return true;
}

void specEnable(bool on)
{
  if(on == enabled) return;
  if(on)
  {
    if(!specSetup() || !audioCaptureAcquire()) return;
    readPos = audioWritePos();
    enabled = true;
  }
  else
  {
    audioCaptureRelease();
    enabled = false;
  }
}

bool specEnabled() { return enabled; }

bool specTick()
{
  if(!enabled) return false;
  uint32_t now = millis();
  if(now - lastRowMs < ROW_MS) return false;
  if(audioWritePos() - readPos < NFFT) return false;
  lastRowMs = now;

  // Analyse the newest NFFT samples; skip anything older
  static int16_t pcm[NFFT];
  static float in[NFFT];
  static kiss_fft_cpx out[NFFT / 2 + 1];
  uint32_t pos = audioWritePos() - NFFT;
  if(audioRead(pos, pcm, NFFT) != NFFT) return false;
  readPos = pos;
  for(int i = 0; i < NFFT; i++) in[i] = pcm[i] * (1.0f / 32768.0f) * window[i];
  kiss_fftr(fftCfg, in, out);

  newest = (newest + 1) % SPEC_ROWS;
  float db[SPEC_BINS];
  float lo = 1e9f, hi = -1e9f;
  for(int i = 0; i < SPEC_BINS; i++)
  {
    float p = out[i].r * out[i].r + out[i].i * out[i].i;
    db[i] = 10.0f * log10f(p + 1e-12f);
    trace[i] = trace[i] * 0.6f + db[i] * 0.4f;
    if(db[i] < lo) lo = db[i];
    if(db[i] > hi) hi = db[i];
  }
  // Track the noise floor (30th percentile) and the peaks for automatic contrast
  float sorted[SPEC_BINS];
  memcpy(sorted, db, sizeof(sorted));
  int k = SPEC_BINS * 3 / 10;
  std::nth_element(sorted, sorted + k, sorted + SPEC_BINS);
  float fl = sorted[k];
  floorDb = floorDb * 0.93f + (fl - 4) * 0.07f;
  topDb = topDb * 0.93f + fmaxf(fl + 30, hi) * 0.07f;
  float span = fmaxf(topDb - floorDb, 10.0f);
  for(int i = 0; i < SPEC_BINS; i++)
  {
    float v = (db[i] - floorDb) / span * 255.0f;
    rows[newest][i] = v < 0 ? 0 : v > 255 ? 255 : (uint8_t)v;
  }
  return true;
}

float specLevel(int loHz, int hiHz)
{
  if(!rows) return 0;
  float binHz = AUDIO_RATE / (float)NFFT;
  int a = (int)(loHz / binHz), b = (int)(hiHz / binHz);
  if(b >= SPEC_BINS) b = SPEC_BINS - 1;
  if(b <= a) return 0;
  float span = fmaxf(topDb - floorDb, 10.0f), s = 0;
  for(int i = a; i <= b; i++) s += fminf(fmaxf((trace[i] - floorDb) / span, 0.0f), 1.0f);
  return s / (b - a + 1);
}

void specDraw(int x, int y, int w, int h, int traceH, int maxHz)
{
  if(!rows) { spr.fillRect(x, y, w, h, rgb565(20, 52, 160)); return; }
  float binsPerPx = (maxHz / (AUDIO_RATE / (float)NFFT)) / w;
  int wfY = y + traceH, wfH = h - traceH;

  // Waterfall: newest row on top
  for(int r = 0; r < wfH && r < SPEC_ROWS; r++)
  {
    const uint8_t *row = rows[(newest - r + SPEC_ROWS) % SPEC_ROWS];
    for(int px = 0; px < w; px++)
    {
      int b0 = (int)(px * binsPerPx), b1 = (int)((px + 1) * binsPerPx);
      uint8_t v = row[b0 < SPEC_BINS ? b0 : SPEC_BINS - 1];
      for(int b = b0 + 1; b < b1 && b < SPEC_BINS; b++) if(row[b] > v) v = row[b];
      spr.drawPixel(x + px, wfY + r, palette[v >> 2]);
    }
  }
  if(wfH > SPEC_ROWS) spr.fillRect(x, wfY + SPEC_ROWS, w, wfH - SPEC_ROWS, palette[0]);

  if(traceH <= 0) return;
  spr.fillRect(x, y, w, traceH, rgb565(24, 64, 180));
  float span = fmaxf(topDb - floorDb, 10.0f);
  int prevY = -1;
  for(int px = 0; px < w; px++)
  {
    int b = (int)(px * binsPerPx);
    if(b >= SPEC_BINS) b = SPEC_BINS - 1;
    float v = (trace[b] - floorDb) / span;
    int ty = y + traceH - 1 - (int)(fminf(fmaxf(v, 0.0f), 1.0f) * (traceH - 2));
    if(prevY >= 0) spr.drawLine(x + px - 1, prevY, x + px, ty, rgb565(235, 245, 255));
    prevY = ty;
  }
}
