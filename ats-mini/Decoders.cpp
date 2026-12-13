#include <Arduino.h>
#include "Decoders.h"
#include "Common.h"
#include "Menu.h"
#include "Utils.h"
#include "AudioCapture.h"
#include "RxWeb.h"
#include "Wspr.h"
#include "TextDecoders.h"
#include "SstvDecoder.h"
#include "FaxDecoder.h"
#include "src/ft8/monitor.h"
#include "src/ft8/decode.h"
#include "src/ft8/message.h"
#include "src/js8/js8.h"

#include <mutex>
#include <deque>
#include <atomic>
#include <sys/time.h>
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

// Each mode works on whole UTC time slots. A low-priority task copies the
// slot's audio out of the capture ring as it arrives, then decodes it after
// the slot ends while the next slot keeps accumulating in the ring.

static std::atomic<int> requestedMode{DEC_OFF};
static int activeMode = DEC_OFF;             // main loop view
static TaskHandle_t decodeTask = nullptr;
static std::atomic<uint32_t> captureFrom{0}; // first sample captured for the decoder

static std::mutex outMutex;
static std::deque<String> outbox;            // messages waiting for broadcast
static std::deque<String> history;           // recent decodes for page reloads
static constexpr size_t HISTORY_MAX = 80;

static DecodeRow rows[48];
static int rowCount = 0, rowHead = 0;
static std::atomic<uint32_t> seq{0};

//
// Long decode log in PSRAM
//
static constexpr size_t LOG_MAX = 4000;
static LogEntry *logBuf = nullptr;
static size_t logHead = 0, logCount = 0;

static void logAppend(int m, int64_t slotEpochUs, uint32_t freq, float dt, int df, int snr, const char *msg)
{
  std::lock_guard<std::mutex> lock(outMutex);
  if(!logBuf) logBuf = (LogEntry *)heap_caps_calloc(LOG_MAX, sizeof(LogEntry), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if(!logBuf) return;
  LogEntry &e = logBuf[logHead];
  e.epoch = (uint32_t)(slotEpochUs / 1000000);
  e.freq = freq;
  e.dt10 = (int16_t)lrintf(dt * 10);
  e.df = constrain(df, 0, 65535);
  e.snr = constrain(snr, -99, 99);
  e.mode = m;
  strncpy(e.msg, msg, sizeof(e.msg) - 1);
  e.msg[sizeof(e.msg) - 1] = 0;
  logHead = (logHead + 1) % LOG_MAX;
  if(logCount < LOG_MAX) logCount++;
}

size_t decoderLogCount()
{
  std::lock_guard<std::mutex> lock(outMutex);
  return logCount;
}

bool decoderLogGet(size_t i, LogEntry &e)
{
  std::lock_guard<std::mutex> lock(outMutex);
  if(!logBuf || i >= logCount) return false;
  e = logBuf[(logHead + LOG_MAX - logCount + i) % LOG_MAX];
  return true;
}

void decoderLogClear();   // defined after the text log

static void addRow(int m, const String &ts, int snr, int df, const char *msg)
{
  std::lock_guard<std::mutex> lock(outMutex);
  DecodeRow &r = rows[rowHead];
  strncpy(r.ts, ts.c_str(), sizeof(r.ts) - 1); r.ts[sizeof(r.ts) - 1] = 0;
  r.mode = m;
  r.snr = constrain(snr, -60, 60);
  r.df = constrain(df, 0, 6000);
  strncpy(r.msg, msg, sizeof(r.msg) - 1); r.msg[sizeof(r.msg) - 1] = 0;
  rowHead = (rowHead + 1) % 48;
  if(rowCount < 48) rowCount++;
  seq++;
}

int decoderRows(DecodeRow *out, int max)
{
  std::lock_guard<std::mutex> lock(outMutex);
  int n = rowCount < max ? rowCount : max;
  for(int i = 0; i < n; i++) out[i] = rows[(rowHead - 1 - i + 48) % 48];
  return n;
}

uint32_t decoderSeq() { return seq.load(); }

static volatile bool busy = false;
static volatile int lastCount = -1;
static volatile int64_t lastSlotEpoch = 0;
static volatile int slotProgress = 0;        // 0..100 of the current slot
static char statusBuf[200];

static const char *modeName(int m)
{
  switch(m)
  {
    case DEC_FT8: return "FT8";
    case DEC_FT4: return "FT4";
    case DEC_WSPR: return "WSPR";
    case DEC_CW: return "CW";
    case DEC_RTTY: return "RTTY";
    case DEC_PSK31: return "PSK31";
    case DEC_NAVTEX: return "NAVTEX";
    case DEC_SSTV: return "SSTV";
    case DEC_WEFAX: return "WEFAX";
    case DEC_JS8: return "JS8";
    default: return "OFF";
  }
}

static int64_t slotPeriodUs(int m)
{
  switch(m)
  {
    case DEC_FT8: return 15000000;
    case DEC_FT4: return 7500000;
    case DEC_WSPR: return 120000000;
    case DEC_JS8: return 15000000;
    default: return 0;
  }
}

// Seconds of audio each mode needs from the start of its slot
static uint32_t slotSamples(int m)
{
  switch(m)
  {
    case DEC_FT8: return 15 * AUDIO_RATE - AUDIO_RATE / 5;
    case DEC_FT4: return AUDIO_RATE * 15 / 2 - AUDIO_RATE / 5;
    case DEC_WSPR: return 116 * AUDIO_RATE;
    case DEC_JS8: return 15 * AUDIO_RATE - AUDIO_RATE / 5;
    default: return 0;
  }
}

static void publish(const String &json, bool keep)
{
  std::lock_guard<std::mutex> lock(outMutex);
  if(outbox.size() < 120) outbox.push_back(json);
  if(keep)
  {
    history.push_back(json);
    while(history.size() > HISTORY_MAX) history.pop_front();
  }
}

static void jsonEscape(String &out, const char *s)
{
  for(; *s; s++)
  {
    if(*s == '"' || *s == '\\') out += '\\';
    if((uint8_t)*s >= 0x20) out += *s;
  }
}

//
// FT8/FT4 callsign hash table (from the ft8_lib demo, MIT license)
//
#define CALLSIGN_HASHTABLE_SIZE 256
static struct { char callsign[12]; uint32_t hash; } callsignTable[CALLSIGN_HASHTABLE_SIZE];

static void hashtableCleanup(uint8_t maxAge)
{
  for(int i = 0; i < CALLSIGN_HASHTABLE_SIZE; i++)
  {
    if(!callsignTable[i].callsign[0]) continue;
    uint8_t age = (uint8_t)(callsignTable[i].hash >> 24);
    if(age > maxAge) { callsignTable[i].callsign[0] = 0; callsignTable[i].hash = 0; }
    else callsignTable[i].hash = (((uint32_t)age + 1u) << 24) | (callsignTable[i].hash & 0x3FFFFFu);
  }
}

static void hashtableAdd(const char *callsign, uint32_t hash)
{
  uint16_t hash10 = (hash >> 12) & 0x3FFu;
  int idx = (hash10 * 23) % CALLSIGN_HASHTABLE_SIZE;
  for(int n = 0; n < CALLSIGN_HASHTABLE_SIZE && callsignTable[idx].callsign[0]; n++)
  {
    if((callsignTable[idx].hash & 0x3FFFFFu) == hash && !strcmp(callsignTable[idx].callsign, callsign))
    {
      callsignTable[idx].hash &= 0x3FFFFFu;
      return;
    }
    idx = (idx + 1) % CALLSIGN_HASHTABLE_SIZE;
  }
  strncpy(callsignTable[idx].callsign, callsign, 11);
  callsignTable[idx].callsign[11] = 0;
  callsignTable[idx].hash = hash;
}

static bool hashtableLookup(ftx_callsign_hash_type_t type, uint32_t hash, char *callsign)
{
  uint8_t shift = type == FTX_CALLSIGN_HASH_10_BITS ? 12 : (type == FTX_CALLSIGN_HASH_12_BITS ? 10 : 0);
  uint16_t hash10 = (hash >> (12 - shift)) & 0x3FFu;
  int idx = (hash10 * 23) % CALLSIGN_HASHTABLE_SIZE;
  for(int n = 0; n < CALLSIGN_HASHTABLE_SIZE && callsignTable[idx].callsign[0]; n++)
  {
    if(((callsignTable[idx].hash & 0x3FFFFFu) >> shift) == hash)
    {
      strcpy(callsign, callsignTable[idx].callsign);
      return true;
    }
    idx = (idx + 1) % CALLSIGN_HASHTABLE_SIZE;
  }
  callsign[0] = 0;
  return false;
}

static ftx_callsign_hash_interface_t hashIf = { hashtableLookup, hashtableAdd };

static String slotTimeText(int64_t slotEpochUs)
{
  time_t t = slotEpochUs / 1000000;
  struct tm tm;
  gmtime_r(&t, &tm);
  char buf[8];
  snprintf(buf, sizeof(buf), "%02d%02d%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
  return buf;
}

// Long decodes pause for 1 ms every 20 ms. Without it they would starve
// core 0's idle task, which the task watchdog watches (it reboots the radio
// on timeout), and Wi-Fi.
static void decoderYield()
{
  static int64_t last = 0;
  int64_t now = esp_timer_get_time();
  if(now - last > 20000) { vTaskDelay(1); last = esp_timer_get_time(); }
}

static int decodeFtx(int m, const int16_t *audio, uint32_t n, int64_t slotEpochUs, uint32_t dialHz)
{
  monitor_t mon;
  monitor_config_t cfg = {};
  cfg.f_min = 200;
  cfg.f_max = 3000;
  cfg.sample_rate = AUDIO_RATE;
  cfg.time_osr = 2;
  cfg.freq_osr = 2;
  cfg.protocol = m == DEC_FT4 ? FTX_PROTOCOL_FT4 : FTX_PROTOCOL_FT8;
  monitor_init(&mon, &cfg);
  if(!mon.wf.mag || !mon.fft_in || !mon.fft_out) { monitor_free(&mon); return -1; }

  float *frame = (float *)malloc(mon.block_size * sizeof(float));
  if(!frame) { monitor_free(&mon); return -1; }
  int blocks = 0;
  for(uint32_t pos = 0; pos + mon.block_size <= n; pos += mon.block_size)
  {
    if((++blocks & 3) == 0) decoderYield();
    for(int i = 0; i < mon.block_size; i++) frame[i] = audio[pos + i] / 32768.0f;
    monitor_process(&mon, frame);
  }
  free(frame);

  static constexpr int MAX_CANDIDATES = 140, MAX_DECODED = 50;
  ftx_candidate_t *candidates = (ftx_candidate_t *)malloc(sizeof(ftx_candidate_t) * MAX_CANDIDATES);
  ftx_message_t *decoded = (ftx_message_t *)malloc(sizeof(ftx_message_t) * MAX_DECODED);
  if(!candidates || !decoded) { free(candidates); free(decoded); monitor_free(&mon); return -1; }

  decoderYield();
  int numCand = ftx_find_candidates(&mon.wf, MAX_CANDIDATES, candidates, 10);
  decoderYield();
  int numDecoded = 0;
  String ts = slotTimeText(slotEpochUs);

  for(int c = 0; c < numCand && numDecoded < MAX_DECODED; c++)
  {
    if((c & 3) == 0) decoderYield();
    const ftx_candidate_t *cand = &candidates[c];
    ftx_message_t message;
    ftx_decode_status_t status;
    if(!ftx_decode_candidate(&mon.wf, cand, 25, &message, &status)) continue;

    bool dup = false;
    for(int i = 0; i < numDecoded; i++)
      if(decoded[i].hash == message.hash && !memcmp(decoded[i].payload, message.payload, sizeof(message.payload)))
      { dup = true; break; }
    if(dup) continue;
    decoded[numDecoded++] = message;

    char text[FTX_MAX_MESSAGE_LENGTH];
    ftx_message_offsets_t offsets;
    if(ftx_message_decode(&message, &hashIf, text, &offsets) != FTX_MESSAGE_RC_OK) continue;

    float df = (mon.min_bin + cand->freq_offset + (float)cand->freq_sub / mon.wf.freq_osr) / mon.symbol_period;
    float dt = (cand->time_offset + (float)cand->time_sub / mon.wf.time_osr) * mon.symbol_period;
    float snr = cand->score * 0.5f - 24.0f;   // rough, ft8_lib has no real SNR estimate

    String j = "{\"t\":\"dec\",\"p\":\"";
    j += modeName(m);
    j += "\",\"ts\":\""; j += ts;
    j += "\",\"snr\":"; j += String((int)lrintf(snr));
    j += ",\"dt\":"; j += String(dt - (m == DEC_FT4 ? 0.5f : 0.5f), 1);
    j += ",\"df\":"; j += String((int)lrintf(df));
    j += ",\"f\":"; j += String((unsigned long)(dialHz + (uint32_t)lrintf(df)));
    j += ",\"msg\":\""; jsonEscape(j, text);
    j += "\"}";
    publish(j, true);
    addRow(m, ts, (int)lrintf(snr), (int)lrintf(df), text);
    logAppend(m, slotEpochUs, dialHz + (uint32_t)lrintf(df), dt - 0.5f, (int)lrintf(df), (int)lrintf(snr), text);
  }
  hashtableCleanup(10);
  free(candidates);
  free(decoded);
  monitor_free(&mon);
  return numDecoded;
}

static int decodeWsprSlot(const int16_t *audio, uint32_t n, int64_t slotEpochUs, uint32_t dialHz)
{
  static WsprSpot spots[32];
  wsprYield = decoderYield;
  int found = wsprDecode(audio, n, AUDIO_RATE, spots, 32);
  if(found < 0) return found;
  String ts = slotTimeText(slotEpochUs);
  for(int i = 0; i < found; i++)
  {
    const WsprSpot &s = spots[i];
    String j = "{\"t\":\"dec\",\"p\":\"WSPR\",\"ts\":\"";
    j += ts;
    j += "\",\"snr\":"; j += String((int)lrintf(s.snr));
    j += ",\"dt\":"; j += String(s.dt, 1);
    j += ",\"df\":"; j += String((int)lrintf(s.freq));
    j += ",\"drift\":"; j += s.drift;
    j += ",\"f\":"; j += String((unsigned long)(dialHz + (uint32_t)lrintf(s.freq)));
    j += ",\"msg\":\""; jsonEscape(j, s.message);
    j += "\"}";
    publish(j, true);
    addRow(DEC_WSPR, ts, (int)lrintf(s.snr), (int)lrintf(s.freq), s.message);
    logAppend(DEC_WSPR, slotEpochUs, dialHz + (uint32_t)lrintf(s.freq), s.dt, (int)lrintf(s.freq), (int)lrintf(s.snr), s.message);
  }
  return found;
}

//
// Text modes: continuous decoding into a text ring
//
static constexpr size_t TEXT_RING = 2048;
static char textRing[TEXT_RING];
static size_t textHead = 0, textLen = 0;
static char textInfo[48] = "";
static String textBatch;

// Text log for export: 32 KB ring in PSRAM
static constexpr size_t TEXT_LOG = 32768;
static char *textLog = nullptr;
static size_t textLogHead = 0, textLogLen = 0;

static void textLogPut(char c)
{
  if(!textLog) textLog = (char *)heap_caps_malloc(TEXT_LOG, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if(!textLog) return;
  textLog[textLogHead] = c;
  textLogHead = (textLogHead + 1) % TEXT_LOG;
  if(textLogLen < TEXT_LOG) textLogLen++;
}

size_t decoderTextLogSize()
{
  std::lock_guard<std::mutex> lock(outMutex);
  return textLogLen;
}

size_t decoderTextLogRead(size_t offset, char *out, size_t max)
{
  std::lock_guard<std::mutex> lock(outMutex);
  if(!textLog || offset >= textLogLen) return 0;
  size_t n = textLogLen - offset < max ? textLogLen - offset : max;
  size_t start = (textLogHead + TEXT_LOG - textLogLen + offset) % TEXT_LOG;
  for(size_t i = 0; i < n; i++) out[i] = textLog[(start + i) % TEXT_LOG];
  return n;
}

void decoderLogClear()
{
  std::lock_guard<std::mutex> lock(outMutex);
  logHead = logCount = 0;
  textLogHead = textLogLen = 0;
  rowCount = rowHead = 0;
  history.clear();
  seq++;
}

static void textEmit(char c, void *)
{
  std::lock_guard<std::mutex> lock(outMutex);
  textLogPut(c);
  textRing[textHead] = c;
  textHead = (textHead + 1) % TEXT_RING;
  if(textLen < TEXT_RING) textLen++;
  if(textBatch.length() < 400)
  {
    if(c == '\n') textBatch += "\\n";
    else if(c == '"' || c == '\\') { textBatch += '\\'; textBatch += c; }
    else if((uint8_t)c >= 0x20) textBatch += c;
  }
  seq++;
}

size_t decoderText(char *out, size_t max)
{
  std::lock_guard<std::mutex> lock(outMutex);
  size_t n = textLen < max - 1 ? textLen : max - 1;
  for(size_t i = 0; i < n; i++) out[i] = textRing[(textHead + TEXT_RING - n + i) % TEXT_RING];
  out[n] = 0;
  return n;
}

void decoderTextInfo(char *out, size_t max)
{
  std::lock_guard<std::mutex> lock(outMutex);
  strncpy(out, textInfo, max - 1);
  out[max - 1] = 0;
}

//
// SSTV pictures
//
static uint16_t *images[SSTV_SLOTS];
static char imageInfo[SSTV_SLOTS][48];
static int imageLines[SSTV_SLOTS];
static int imageCount = 0, imageHead = 0, imageCur = -1;
static bool sstvActive = false;
static char sstvState[48] = "";

static void sstvStart(const char *name, void *)
{
  std::lock_guard<std::mutex> lock(outMutex);
  int slot = imageHead;
  if(!images[slot])
    images[slot] = (uint16_t *)heap_caps_malloc(SSTV_W * SSTV_H * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if(!images[slot]) return;
  memset(images[slot], 0, SSTV_W * SSTV_H * 2);
  time_t now = time(nullptr);
  struct tm tm;
  gmtime_r(&now, &tm);
  snprintf(imageInfo[slot], sizeof(imageInfo[slot]), "%s  %04d-%02d-%02d %02d:%02d UTC  %lu kHz", name,
           tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min,
           (unsigned long)(currentFrequency / 1000));
  imageLines[slot] = 0;
  imageCur = slot;
  imageHead = (imageHead + 1) % SSTV_SLOTS;
  if(imageCount < SSTV_SLOTS) imageCount++;
  sstvActive = true;
  snprintf(sstvState, sizeof(sstvState), "%s", name);
  seq++;
}

static void sstvLine(int line, const uint16_t *px, void *)
{
  std::lock_guard<std::mutex> lock(outMutex);
  if(imageCur < 0 || !images[imageCur]) return;
  memcpy(images[imageCur] + line * SSTV_W, px, SSTV_W * 2);
  imageLines[imageCur] = line + 1;
  seq++;
}

static void sstvDone(void *)
{
  {
    std::lock_guard<std::mutex> lock(outMutex);
    sstvActive = false;
    seq++;
  }
  publish("{\"t\":\"img\"}", false);
}

int sstvImageCount()
{
  std::lock_guard<std::mutex> lock(outMutex);
  return imageCount;
}

bool sstvImageGet(int i, const uint16_t **pixels, char *info, size_t infoLen, int *lines)
{
  std::lock_guard<std::mutex> lock(outMutex);
  if(i < 0 || i >= imageCount) return false;
  int slot = (imageHead - 1 - i + SSTV_SLOTS * 2) % SSTV_SLOTS;
  if(!images[slot]) return false;
  *pixels = images[slot];
  if(info) { strncpy(info, imageInfo[slot], infoLen - 1); info[infoLen - 1] = 0; }
  if(lines) *lines = imageLines[slot];
  return true;
}

bool sstvReceiving() { return sstvActive; }

void sstvStatus(char *out, size_t max)
{
  std::lock_guard<std::mutex> lock(outMutex);
  strncpy(out, sstvState, max - 1);
  out[max - 1] = 0;
}

//
// JS8: 15 s slots; frames of one message arrive in consecutive slots on the
// same audio frequency, so they are joined per frequency before showing.
//
struct Js8Thread { bool used; int df; int snr; int64_t slot; char text[200]; };
static Js8Thread js8Threads[8];

static void js8Flush(Js8Thread &t, int64_t slotEpochUs, uint32_t dialHz)
{
  if(!t.used) return;
  t.used = false;
  if(!t.text[0]) return;
  char line[240];
  time_t ts = t.slot / 1000000;
  struct tm tm;
  gmtime_r(&ts, &tm);
  snprintf(line, sizeof(line), "%02d%02d %4d %+3d  %s", tm.tm_hour, tm.tm_min, t.df, t.snr, t.text);
  for(const char *c = line; *c; c++) textEmit(*c, nullptr);
  textEmit('\n', nullptr);

  String j = "{\"t\":\"dec\",\"p\":\"JS8\",\"ts\":\"";
  j += slotTimeText(t.slot);
  j += "\",\"snr\":"; j += t.snr;
  j += ",\"dt\":0,\"df\":"; j += t.df;
  j += ",\"f\":"; j += String((unsigned long)(dialHz + t.df));
  j += ",\"msg\":\""; jsonEscape(j, t.text);
  j += "\"}";
  publish(j, true);
  logAppend(DEC_JS8, t.slot, dialHz + t.df, 0, t.df, t.snr, t.text);
  (void)slotEpochUs;
}

static int decodeJs8Slot(const int16_t *audio, uint32_t n, int64_t slotEpochUs, uint32_t dialHz)
{
  const js8_submode_info_t *sm = js8_submode(JS8_NORMAL);
  monitor_t mon;
  monitor_config_t cfg = {};
  cfg.f_min = 200;
  cfg.f_max = 3000;
  cfg.sample_rate = AUDIO_RATE;
  cfg.time_osr = 2;
  cfg.freq_osr = 2;
  cfg.protocol = FTX_PROTOCOL_FT8;
  cfg.symbol_period = sm->symbol_period;
  cfg.slot_time = sm->slot_time;
  monitor_init(&mon, &cfg);
  if(!mon.wf.mag || !mon.fft_in || !mon.fft_out) { monitor_free(&mon); return -1; }

  float *frame = (float *)malloc(mon.block_size * sizeof(float));
  if(!frame) { monitor_free(&mon); return -1; }
  int blocks = 0;
  for(uint32_t pos = 0; pos + mon.block_size <= n; pos += mon.block_size)
  {
    if((++blocks & 3) == 0) decoderYield();
    for(int i = 0; i < mon.block_size; i++) frame[i] = audio[pos + i] / 32768.0f;
    monitor_process(&mon, frame);
  }
  free(frame);

  static constexpr int MAX_CANDIDATES = 140, MAX_DECODED = 40;
  ftx_candidate_t *candidates = (ftx_candidate_t *)malloc(sizeof(ftx_candidate_t) * MAX_CANDIDATES);
  js8_frame_t *frames = (js8_frame_t *)malloc(sizeof(js8_frame_t) * MAX_DECODED);
  if(!candidates || !frames) { free(candidates); free(frames); monitor_free(&mon); return -1; }

  decoderYield();
  int numCand = js8_find_candidates(&mon.wf, sm->costas, MAX_CANDIDATES, candidates, 10);
  decoderYield();
  int numDecoded = 0;
  int64_t period = slotPeriodUs(DEC_JS8);

  for(int c = 0; c < numCand && numDecoded < MAX_DECODED; c++)
  {
    if((c & 3) == 0) decoderYield();
    js8_frame_t f;
    if(!js8_decode_candidate(&mon.wf, &candidates[c], 30, &f)) continue;
    bool dup = false;
    for(int i = 0; i < numDecoded && !dup; i++)
      dup = !memcmp(frames[i].bits, f.bits, sizeof(f.bits));
    if(dup) continue;
    frames[numDecoded++] = f;

    char text[120];
    if(!js8_frame_text(&f, text, sizeof(text))) continue;
    int df = (int)lrintf((mon.min_bin + candidates[c].freq_offset + (float)candidates[c].freq_sub / mon.wf.freq_osr) / mon.symbol_period);
    int snr = (int)lrintf(candidates[c].score * 0.5f - 24.0f);

    // Continue the message on this frequency, or start a new one
    Js8Thread *t = nullptr;
    for(Js8Thread &x : js8Threads)
      if(x.used && abs(x.df - df) <= 10 && slotEpochUs - x.slot <= period) { t = &x; break; }
    if(t && (f.flags & JS8_FLAG_FIRST)) { js8Flush(*t, slotEpochUs, dialHz); t = nullptr; }
    if(!t)
    {
      for(Js8Thread &x : js8Threads) if(!x.used) { t = &x; break; }
      if(!t) { t = &js8Threads[0]; js8Flush(*t, slotEpochUs, dialHz); }
      t->used = true;
      t->df = df;
      t->snr = snr;
      t->text[0] = 0;
    }
    t->slot = slotEpochUs;
    if(strlen(t->text) + strlen(text) + 1 >= sizeof(t->text)) { js8Flush(*t, slotEpochUs, dialHz); t->used = true; t->text[0] = 0; }
    strcat(t->text, text);
    if(f.flags & JS8_FLAG_LAST) js8Flush(*t, slotEpochUs, dialHz);
  }

  // Messages with no frame in this slot are complete
  for(Js8Thread &x : js8Threads)
    if(x.used && x.slot < slotEpochUs) js8Flush(x, slotEpochUs, dialHz);

  {
    std::lock_guard<std::mutex> lock(outMutex);
    snprintf(textInfo, sizeof(textInfo), "JS8 NORMAL  %d frame%s in the last slot", numDecoded, numDecoded == 1 ? "" : "s");
    seq++;
  }
  free(candidates);
  free(frames);
  monitor_free(&mon);
  return numDecoded;
}

static void runSstvMode(int m)
{
  SstvDecoder *sd = new SstvDecoder(AUDIO_RATE);
  if(!sd || !sd->ok()) { delete sd; requestedMode = DEC_OFF; return; }
  sd->onStart(sstvStart, nullptr);
  sd->onLine(sstvLine);
  sd->onDone(sstvDone);
  static int16_t chunk[1200];
  uint32_t pos = audioWritePos();
  uint32_t lastInfo = 0;
  while(requestedMode.load() == m && audioCaptureRunning())
  {
    size_t n = audioRead(pos, chunk, 1200);
    if(n) { sd->process(chunk, n); decoderYield(); }
    else vTaskDelay(pdMS_TO_TICKS(20));
    uint32_t now = millis();
    if(now - lastInfo > 500)
    {
      lastInfo = now;
      std::lock_guard<std::mutex> lock(outMutex);
      if(sd->receiving()) snprintf(sstvState, sizeof(sstvState), "%s  line %d/256", sd->modeName(), sd->line());
      else if(sd->lastVis() >= 0) snprintf(sstvState, sizeof(sstvState), "Waiting for VIS (last %d)", sd->lastVis());
      else snprintf(sstvState, sizeof(sstvState), "Waiting for VIS");
      seq++;
    }
  }
  sd->stop();
  delete sd;
  std::lock_guard<std::mutex> lock(outMutex);
  sstvActive = false;
}

//
// WEFAX chart
//
static uint8_t *faxBuf = nullptr;
static int faxLines = 0;
static std::atomic<int> faxSt{0}, faxReq{0}, faxReqArg{0};
static std::atomic<bool> faxAutoOn{true};
static std::atomic<int> faxLpmVal{120};

static void faxLine(const uint8_t *px, void *)
{
  std::lock_guard<std::mutex> lock(outMutex);
  if(!faxBuf) return;
  if(faxLines >= FAX_MAX_LINES)
  {
    // Chart longer than the buffer: scroll up by 100 lines
    memmove(faxBuf, faxBuf + 100 * FAX_W, (FAX_MAX_LINES - 100) * FAX_W);
    faxLines -= 100;
  }
  memcpy(faxBuf + faxLines * FAX_W, px, FAX_W);
  faxLines++;
  seq++;
}

static void faxStateCb(int s, void *)
{
  if(s == FaxDecoder::PHASING || (s == FaxDecoder::IMAGE && faxSt.load() != FaxDecoder::PHASING))
  {
    std::lock_guard<std::mutex> lock(outMutex);
    faxLines = 0;            // a new chart starts
  }
  faxSt = s;
  seq++;
  if(s == FaxDecoder::STOPPED) publish("{\"t\":\"fax\"}", false);
}

bool faxImage(const uint8_t **pixels, int *lines)
{
  std::lock_guard<std::mutex> lock(outMutex);
  if(!faxBuf) return false;
  *pixels = faxBuf;
  *lines = faxLines;
  return true;
}
int faxState() { return faxSt.load(); }
bool faxAuto() { return faxAutoOn.load(); }
int faxLpm() { return faxLpmVal.load(); }
void faxRequest(int req, int arg) { faxReqArg = arg; faxReq = req; }

static void runFaxMode(int m)
{
  if(!faxBuf) faxBuf = (uint8_t *)heap_caps_malloc(FAX_W * FAX_MAX_LINES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  FaxDecoder *fd = new FaxDecoder(AUDIO_RATE);
  if(!faxBuf || !fd || !fd->ok()) { delete fd; requestedMode = DEC_OFF; return; }
  fd->onLine(faxLine, nullptr);
  fd->onState(faxStateCb);
  fd->setAuto(faxAutoOn.load());
  fd->setLpm(faxLpmVal.load());
  faxSt = FaxDecoder::IDLE;
  static int16_t chunk[1200];
  uint32_t pos = audioWritePos();
  while(requestedMode.load() == m && audioCaptureRunning())
  {
    int req = faxReq.exchange(0);
    switch(req)
    {
      case FAX_START: fd->start(); break;
      case FAX_STOP: fd->stop(); break;
      case FAX_AUTO_ON: fd->setAuto(true); faxAutoOn = true; break;
      case FAX_AUTO_OFF: fd->setAuto(false); faxAutoOn = false; break;
      case FAX_LPM: fd->setLpm(faxReqArg.load()); faxLpmVal = faxReqArg.load(); break;
      default: break;
    }
    if(req) seq++;
    size_t n = audioRead(pos, chunk, 1200);
    if(n) { fd->process(chunk, n); decoderYield(); }
    else vTaskDelay(pdMS_TO_TICKS(20));
  }
  fd->stop();
  delete fd;
}

static void runTextMode(int m)
{
  if(m == DEC_SSTV) { runSstvMode(m); return; }
  if(m == DEC_WEFAX) { runFaxMode(m); return; }
  static const int map[] = { 0, 0, 0, 0, TXT_CW, TXT_RTTY, TXT_PSK31, TXT_NAVTEX };
  TextDecoder *td = textDecoderCreate(map[m], AUDIO_RATE);
  if(!td) { requestedMode = DEC_OFF; return; }
  td->onChar(textEmit, nullptr);
  {
    // Session header in the exported text log
    char hdr[80];
    time_t now = time(nullptr);
    struct tm tm;
    gmtime_r(&now, &tm);
    snprintf(hdr, sizeof(hdr), "\n=== %04d-%02d-%02d %02d:%02d UTC  %s  %lu.%02lu kHz ===\n",
             tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, modeName(m),
             (unsigned long)(currentFrequency / 1000), (unsigned long)(currentFrequency % 1000 / 10));
    std::lock_guard<std::mutex> lock(outMutex);
    for(const char *p = hdr; *p; p++) textLogPut(*p);
  }
  static int16_t chunk[1200];
  uint32_t pos = audioWritePos();
  uint32_t lastInfo = 0, lastBatch = 0;
  while(requestedMode.load() == m && audioCaptureRunning())
  {
    size_t n = audioRead(pos, chunk, 1200);
    if(n) { td->process(chunk, n); decoderYield(); }
    else vTaskDelay(pdMS_TO_TICKS(20));
    uint32_t now = millis();
    if(now - lastInfo > 500)
    {
      lastInfo = now;
      char buf[48];
      td->info(buf, sizeof(buf));
      std::lock_guard<std::mutex> lock(outMutex);
      if(strcmp(buf, textInfo)) { strcpy(textInfo, buf); seq++; }
    }
    if(now - lastBatch > 300)
    {
      lastBatch = now;
      String j;
      {
        std::lock_guard<std::mutex> lock(outMutex);
        if(textBatch.length())
        {
          j = "{\"t\":\"txt\",\"p\":\""; j += modeName(m); j += "\",\"c\":\""; j += textBatch; j += "\"}";
          textBatch = "";
        }
      }
      if(j.length()) publish(j, false);
    }
  }
  delete td;
}

static int64_t epochNowUs(int64_t *monoUs)
{
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  if(monoUs) *monoUs = esp_timer_get_time();
  return (int64_t)tv.tv_sec * 1000000 + tv.tv_usec;
}

static void decodeLoop(void *)
{
  int16_t *buffer = nullptr;
  uint32_t bufferSize = 0;

  for(;;)
  {
    int m = requestedMode.load();
    if(decoderIsText(m) && audioCaptureRunning())
    {
      slotProgress = 0;
      runTextMode(m);
      continue;
    }
    if(m == DEC_OFF || decoderIsText(m) || !clockAvailable() || !audioCaptureRunning())
    {
      slotProgress = 0;
      vTaskDelay(pdMS_TO_TICKS(200));
      continue;
    }

    uint32_t need = slotSamples(m);
    if(bufferSize < need)
    {
      free(buffer);
      buffer = (int16_t *)heap_caps_malloc(need * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      bufferSize = buffer ? need : 0;
      if(!buffer)
      {
        publish("{\"t\":\"err\",\"msg\":\"Not enough PSRAM for the decoder\"}", false);
        requestedMode = DEC_OFF;
        continue;
      }
    }

    // Pick the earliest slot whose start is still in the ring and was captured
    int64_t mono;
    int64_t now = epochNowUs(&mono);
    int64_t period = slotPeriodUs(m);
    int64_t slot = now / period * period;
    int64_t offset = now - mono;           // epoch = mono + offset
    uint32_t first = audioSampleAt(slot - offset);
    if((int32_t)(first - captureFrom.load()) < 0 || slot <= lastSlotEpoch)
    {
      slot += period;
      first = audioSampleAt(slot - offset);
    }

    // Copy the slot as it is captured
    uint32_t pos = first, copied = 0;
    uint32_t dialHz = currentFrequency;
    uint8_t dialMode = currentMode;
    bool spoiled = false;
    while(copied < need)
    {
      if(requestedMode.load() != m || !audioCaptureRunning()) { spoiled = true; break; }
      if(currentFrequency != dialHz || currentMode != dialMode)
      {
        // Retuned during the slot: skip it and start with the next one
        spoiled = true;
        break;
      }
      int32_t ahead = (int32_t)(pos - audioWritePos());
      if(ahead >= 0)
      {
        slotProgress = 0;
        vTaskDelay(pdMS_TO_TICKS(ahead / (AUDIO_RATE / 1000) + 50));
        continue;
      }
      uint32_t lost = 0;
      size_t got = audioRead(pos, buffer + copied, need - copied, &lost);
      if(lost) { spoiled = true; break; }
      copied += got;
      slotProgress = copied * 100 / need;
      if(copied < need) vTaskDelay(pdMS_TO_TICKS(200));
    }

    lastSlotEpoch = slot;
    if(spoiled) continue;

    busy = true;
    seq++;
    int n = (m == DEC_WSPR) ? decodeWsprSlot(buffer, need, slot, dialHz)
          : (m == DEC_JS8)  ? decodeJs8Slot(buffer, need, slot, dialHz)
                            : decodeFtx(m, buffer, need, slot, dialHz);
    busy = false;
    lastCount = n;
    seq++;

    String done = "{\"t\":\"slot\",\"p\":\"";
    done += modeName(m);
    done += "\",\"ts\":\""; done += slotTimeText(slot);
    done += "\",\"n\":"; done += n;
    done += '}';
    publish(done, false);
  }
}

void decoderSetMode(const char *name)
{
  int m = DEC_OFF;
  if(!strcasecmp(name, "ft8")) m = DEC_FT8;
  else if(!strcasecmp(name, "ft4")) m = DEC_FT4;
  else if(!strcasecmp(name, "wspr")) m = DEC_WSPR;
  else if(!strcasecmp(name, "cw")) m = DEC_CW;
  else if(!strcasecmp(name, "rtty")) m = DEC_RTTY;
  else if(!strcasecmp(name, "psk31")) m = DEC_PSK31;
  else if(!strcasecmp(name, "navtex")) m = DEC_NAVTEX;
  else if(!strcasecmp(name, "sstv")) m = DEC_SSTV;
  else if(!strcasecmp(name, "wefax")) m = DEC_WEFAX;
  else if(!strcasecmp(name, "js8")) m = DEC_JS8;

  if(m != DEC_OFF && activeMode == DEC_OFF)
  {
    if(!audioCaptureAcquire())
    {
      publish("{\"t\":\"err\",\"msg\":\"GPIO11 audio input not available\"}", false);
      return;
    }
    captureFrom = audioWritePos();
  }
  else if(m == DEC_OFF && activeMode != DEC_OFF)
    audioCaptureRelease();

  if(m != activeMode)
  {
    lastCount = -1; lastSlotEpoch = 0;
    std::lock_guard<std::mutex> lock(outMutex);
    textLen = 0; textInfo[0] = 0;
  }
  activeMode = m;
  requestedMode = m;

  if(m != DEC_OFF && !decodeTask)
    xTaskCreatePinnedToCore(decodeLoop, "decoder", 20480, nullptr, 1, &decodeTask, 0);
}

int decoderMode() { return activeMode; }
int decoderProgress() { return slotProgress; }
int decoderLastCount() { return lastCount; }
bool decoderBusy() { return busy; }

bool decoderTick()
{
  std::deque<String> out;
  {
    std::lock_guard<std::mutex> lock(outMutex);
    out.swap(outbox);
  }
  for(auto &s : out) rxWebBroadcast(s.c_str());
  return false;
}

const char *decoderStatusJson()
{
  snprintf(statusBuf, sizeof(statusBuf),
           "{\"mode\":\"%s\",\"busy\":%s,\"prog\":%d,\"last\":%d,\"clk\":%s}",
           modeName(activeMode), busy ? "true" : "false", slotProgress, lastCount,
           clockAvailable() ? "true" : "false");
  return statusBuf;
}

String decoderHistoryJson()
{
  std::lock_guard<std::mutex> lock(outMutex);
  String s = "[";
  bool firstItem = true;
  for(auto &h : history)
  {
    if(!firstItem) s += ',';
    s += h;
    firstItem = false;
  }
  s += ']';
  return s;
}
