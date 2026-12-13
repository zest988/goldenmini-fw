#include "Common.h"
#include "Utils.h"
#include "Menu.h"
#include "Draw.h"
#include "RfScope.h"

#include <Preferences.h>
#include <esp_heap_caps.h>

static uint8_t *rows = nullptr;          // RF_ROWS x RF_POINTS, row 0 newest
static int rowCount = 0;
static uint8_t sweep[RF_POINTS];
static int sweepN = 0, spanPoints = 0;
static uint32_t spanFrom = 0, spanTo = 0, spanStep = 0;
static uint32_t lastSweepMs = 0, lastFreq = 0, lastFreqChangeMs = 0, lastChunkMs = 0;
static uint8_t lastMode = 0xFF;
static int mode = -1;
static uint16_t palette[64];

static const uint32_t PERIODS[] = { 0, 5000, 15000, 60000 };
static const char *const NAMES[] = { "AUDIO", "RF every 5 s", "RF every 15 s", "RF every 60 s" };

// One sweep is split into pieces so the audio is only muted for a moment at a time
static constexpr int CHUNK = 10;
static constexpr uint32_t CHUNK_GAP_MS = 120;

static uint16_t rgb565(int r, int g, int b) { return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3); }

static void buildPalette()
{
  // Navy background, blue noise floor, light blue to white signals
  static const uint8_t stops[][4] = {
    { 0, 8, 22, 80 }, { 20, 20, 60, 170 }, { 36, 60, 130, 235 },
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

int rfScopeMode()
{
  if(mode < 0)
  {
    Preferences p;
    p.begin("goldenmini", true);
    mode = p.getUChar("rfscope", RF_SCOPE_AUDIO);
    p.end();
    if(mode >= RF_SCOPE_COUNT) mode = RF_SCOPE_AUDIO;
  }
  return mode;
}

void rfScopeSetMode(int m)
{
  mode = ((m % RF_SCOPE_COUNT) + RF_SCOPE_COUNT) % RF_SCOPE_COUNT;
  Preferences p;
  p.begin("goldenmini", false);
  p.putUChar("rfscope", mode);
  p.end();
  lastSweepMs = 0;
}

const char *rfScopeModeName(int m) { return NAMES[((m % RF_SCOPE_COUNT) + RF_SCOPE_COUNT) % RF_SCOPE_COUNT]; }

bool rfScopeActive() { return rfScopeMode() != RF_SCOPE_AUDIO; }

const char *rfScopeModeHint(int m) { return m == RF_SCOPE_AUDIO ? "receiver audio, never interrupted" : "sound stops for a moment each sweep"; }

void rfScopeSpan(uint32_t *from, uint32_t *to)
{
  *from = rowCount ? spanFrom : 0;
  *to = rowCount ? spanTo : 0;
}

// Sweep step: FM 100 kHz, AM the broadcast channel step, SSB 1 kHz
static uint32_t sweepStep()
{
  if(currentMode == FM) return 100000;
  if(currentMode == AM)
  {
    int s = getCurrentStep()->step;
    return s >= 9000 ? s : (currentFrequency < 1800000 ? 9000 : 5000);
  }
  return 1000;
}

static bool store(uint32_t freq, uint8_t rssi, uint8_t snr, void *)
{
  (void)freq; (void)snr;
  if(sweepN < RF_POINTS) sweep[sweepN++] = rssi;
  return sweepN < RF_POINTS;
}

// Frequencies of the sweep now being built
static int64_t rowFrom = 0;
static uint32_t rowStep = 0, rowTo = 0;
static int rowPos = 0;              // next point of the row to measure
static bool rowBusy = false;

static bool startRow()
{
  const Band *band = getCurrentBand();
  uint32_t step = sweepStep();
  uint32_t bandSpan = band->maximumFreq - band->minimumFreq;
  if((uint64_t)step * (RF_POINTS - 1) > bandSpan)
    step = max<uint32_t>(1000, bandSpan / (RF_POINTS - 1) / 1000 * 1000);
  int64_t span = (int64_t)step * (RF_POINTS - 1);
  int64_t from = ((int64_t)(currentFrequency / step) - RF_POINTS / 2) * step;
  if(from + span > band->maximumFreq) from = band->maximumFreq - span;
  if(from < band->minimumFreq) from = band->minimumFreq;
  uint32_t to = from + span > band->maximumFreq ? band->maximumFreq : (uint32_t)(from + span);
  if(to <= from) return false;

  if(!rows)
  {
    rows = (uint8_t *)heap_caps_calloc(RF_ROWS * RF_POINTS, 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if(!rows) return false;
    buildPalette();
  }
  rowFrom = from;
  rowTo = to;
  rowStep = step;
  rowPos = 0;
  sweepN = 0;
  rowBusy = true;
  return true;
}

// Measure up to CHUNK points. Returns true when the row is finished.
static bool runChunk(bool *ok)
{
  uint32_t from = (uint32_t)(rowFrom + (int64_t)rowStep * rowPos);
  int count = RF_POINTS - rowPos < CHUNK ? RF_POINTS - rowPos : CHUNK;
  uint32_t to = from + (uint32_t)rowStep * (count - 1);
  if(to > rowTo) to = rowTo;
  *ok = true;

  const uint32_t saved = currentFrequency;
  int before = sweepN;
  muteOn(MUTE_TEMP, true);
  seekStop = false;
  if(isSSB()) rx.setSSBBfo(0);
  bool done = scanSweep(from, to, rowStep, store, nullptr);
  if(isSSB()) rx.setFrequencyConfirmed(getReceiverFrequency(saved));
  updateFrequency(saved, false);
  muteOn(MUTE_TEMP, false);

  if(!done && sweepN - before < count) { *ok = false; return true; }   // knob or button
  rowPos += count;
  return rowPos >= RF_POINTS || to >= rowTo;
}

static bool commitRow()
{
  if(!rows || !sweepN) return false;
  // A new window (band, mode or a big retune) starts a fresh waterfall
  if((uint32_t)rowFrom != spanFrom || rowStep != spanStep || sweepN != spanPoints) rowCount = 0;
  spanFrom = (uint32_t)rowFrom; spanTo = rowTo; spanStep = rowStep; spanPoints = sweepN;
  memmove(rows + RF_POINTS, rows, (RF_ROWS - 1) * RF_POINTS);
  memcpy(rows, sweep, RF_POINTS);
  for(int i = sweepN; i < RF_POINTS; i++) rows[i] = 0;
  if(rowCount < RF_ROWS) rowCount++;
  return true;
}

bool rfScopeTick(bool allowed)
{
  uint32_t now = millis();
  if(currentFrequency != lastFreq || currentMode != lastMode)
  {
    lastFreq = currentFrequency;
    lastMode = currentMode;
    lastFreqChangeMs = now;
    rowBusy = false;              // tuning cancels the sweep in progress
  }
  if(!allowed || !rfScopeActive()) { rowBusy = false; return false; }

  // Wait until tuning has stopped, then sweep at the chosen rate
  bool quiet = now - lastFreqChangeMs > 1200;
  if(!quiet) { rowBusy = false; return false; }
  if(!rowBusy)
  {
    uint32_t period = PERIODS[rfScopeMode()];
    bool due = !lastSweepMs || now - lastSweepMs > period || lastFreqChangeMs > lastSweepMs;
    if(!due || !startRow()) return false;
  }
  else if(now - lastChunkMs < CHUNK_GAP_MS) return false;   // let the audio play between pieces

  bool ok = true;
  bool finished = runChunk(&ok);
  lastChunkMs = millis();
  if(!ok) { rowBusy = false; lastSweepMs = millis(); return false; }
  if(!finished) return false;
  rowBusy = false;
  lastSweepMs = millis();
  return commitRow();
}

void rfScopeDraw(int x, int y, int w, int h)
{
  if(!rows || !rowCount || !spanPoints)
  {
    spr.fillRect(x, y, w, h, rgb565(8, 22, 80));
    return;
  }
  // Scale between the noise floor and the strongest signal of the visible rows
  int lo = 255, hi = 0;
  const int n = spanPoints;
  for(int r = 0; r < rowCount; r++)
    for(int p = 0; p < n; p++)
    {
      int v = rows[r * RF_POINTS + p];
      lo = min(lo, v);
      hi = max(hi, v);
    }
  int range = max(hi - lo, 12);
  int rh = max(1, h / RF_ROWS);
  for(int r = 0; r < rowCount && r * rh < h; r++)
  {
    const uint8_t *row = rows + r * RF_POINTS;
    for(int p = 0; p < n; p++)
    {
      int x0 = x + p * w / n, x1 = x + (p + 1) * w / n;
      int v = (row[p] - lo) * 63 / range;
      spr.fillRect(x0, y + r * rh, x1 - x0, rh, palette[constrain(v, 0, 63)]);
    }
  }
  int used = rowCount * rh;
  if(used < h) spr.fillRect(x, y + used, w, h - used, palette[0]);

  // Dial position
  if(currentFrequency >= spanFrom && currentFrequency <= spanTo && spanTo > spanFrom)
  {
    int mx = x + (int)((uint64_t)(currentFrequency - spanFrom) * w / ((uint64_t)spanStep * n)) + w / n / 2;
    spr.drawFastVLine(mx, y, h, rgb565(255, 218, 60));
  }
}
