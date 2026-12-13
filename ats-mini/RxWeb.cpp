#include "RxWeb.h"
#include "Common.h"
#include "Menu.h"
#include "Utils.h"
#include "Storage.h"
#include "AudioCapture.h"
#include "Decoders.h"
#include "CallInfo.h"
#include "PageRx.h"
#include "LandMap.h"
#include <memory>

#include <mutex>
#include <vector>
#include <sys/time.h>
#include <WiFi.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

// Binary frame sent to browsers: little-endian header followed by int16 PCM.
//   u8 type (1 = audio), u8 version (1), u16 sample count, u32 index of first sample
static constexpr uint8_t FRAME_AUDIO = 1;
static constexpr size_t FRAME_HEADER = 8;
static constexpr size_t FRAME_MAX_SAMPLES = 1200;   // 100 ms

static AsyncWebSocket ws("/ws");

struct RxClient
{
  uint32_t id;
  bool audio;
  uint32_t pos;
};

static std::mutex clientsMutex;
static std::vector<RxClient> clients;

// Commands arrive on the AsyncTCP task and run on the main loop.
static std::mutex cmdMutex;
static std::vector<String> commands;

static bool speakerOff = false;
static TaskHandle_t streamTask = nullptr;

void rxWebBroadcast(const char *json)
{
  if(ws.count()) ws.textAll(json);
}

static void rxSendHello(AsyncWebSocketClient *client)
{
  String s = "{\"t\":\"hello\",\"rate\":";
  s += AUDIO_RATE;
  s += ",\"adc\":";
  s += audioStats().available ? "true" : "false";
  s += ",\"modes\":[";
  for(int i = 0; i < getTotalModes(); i++)
  {
    if(i) s += ',';
    s += '"'; s += bandModeDesc[i]; s += '"';
  }
  s += "],\"bands\":[";
  for(int i = 0; i < getTotalBands(); i++)
  {
    if(i) s += ',';
    s += "{\"n\":\""; s += bands[i].bandName;
    s += "\",\"min\":"; s += bands[i].minimumFreq;
    s += ",\"max\":"; s += bands[i].maximumFreq;
    s += ",\"m\":"; s += bands[i].bandMode;
    s += '}';
  }
  s += "]}";
  client->text(s);
}

static void rxOnEvent(AsyncWebSocket *server, AsyncWebSocketClient *client, AwsEventType type,
                      void *arg, uint8_t *data, size_t len)
{
  switch(type)
  {
    case WS_EVT_CONNECT:
    {
      std::lock_guard<std::mutex> lock(clientsMutex);
      clients.push_back({client->id(), false, 0});
      rxSendHello(client);
      break;
    }
    case WS_EVT_DISCONNECT:
    {
      bool hadAudio = false;
      {
        std::lock_guard<std::mutex> lock(clientsMutex);
        for(auto it = clients.begin(); it != clients.end(); ++it)
          if(it->id == client->id()) { hadAudio = it->audio; clients.erase(it); break; }
      }
      if(hadAudio) audioCaptureRelease();
      break;
    }
    case WS_EVT_DATA:
    {
      AwsFrameInfo *info = (AwsFrameInfo *)arg;
      if(!info->final || info->index != 0 || info->len != len || info->opcode != WS_TEXT || len > 200) break;
      String cmd;
      cmd.concat((const char *)data, len);
      cmd.trim();

      // Audio subscription is per client, so handle it here
      if(cmd.startsWith("audio "))
      {
        bool on = cmd.endsWith("1");
        bool changed = false;
        {
          std::lock_guard<std::mutex> lock(clientsMutex);
          for(auto &c : clients)
            if(c.id == client->id() && c.audio != on)
            {
              c.audio = on;
              c.pos = audioWritePos();
              changed = true;
            }
        }
        if(changed)
        {
          if(on && !audioCaptureAcquire())
          {
            client->text("{\"t\":\"err\",\"msg\":\"GPIO11 audio input not available\"}");
            std::lock_guard<std::mutex> lock(clientsMutex);
            for(auto &c : clients) if(c.id == client->id()) c.audio = false;
          }
          else if(!on) audioCaptureRelease();
          else
          {
            // Capture may have just started: point the cursor at fresh audio
            std::lock_guard<std::mutex> lock(clientsMutex);
            for(auto &c : clients) if(c.id == client->id()) c.pos = audioWritePos();
          }
        }
        break;
      }
      std::lock_guard<std::mutex> lock(cmdMutex);
      if(commands.size() < 16) commands.push_back(cmd);
      break;
    }
    default:
      break;
  }
}

// Pushes audio to subscribed clients every 50 ms. Slow clients skip ahead
// instead of building up latency.
static void rxStreamLoop(void *)
{
  static uint8_t frame[FRAME_HEADER + FRAME_MAX_SAMPLES * 2];
  int16_t *pcm = (int16_t *)(frame + FRAME_HEADER);
  std::vector<RxClient> snapshot;

  for(;;)
  {
    vTaskDelay(pdMS_TO_TICKS(50));
    {
      std::lock_guard<std::mutex> lock(clientsMutex);
      snapshot = clients;
    }
    for(auto &c : snapshot)
    {
      if(!c.audio) continue;
      uint32_t pos = c.pos;
      // Keep latency under ~0.5 s for clients that cannot keep up
      if(audioWritePos() - pos > AUDIO_RATE / 2) pos = audioWritePos() - AUDIO_RATE / 10;
      while(audioWritePos() - pos >= 240)
      {
        uint32_t first = pos;
        size_t n = audioRead(pos, pcm, FRAME_MAX_SAMPLES);
        if(!n) break;
        frame[0] = FRAME_AUDIO;
        frame[1] = 1;
        frame[2] = n & 0xFF; frame[3] = n >> 8;
        memcpy(frame + 4, &first, 4);
        if(!ws.availableForWrite(c.id))
        {
          pos = audioWritePos();   // drop this chunk
          break;
        }
        ws.binary(c.id, frame, FRAME_HEADER + n * 2);
      }
      std::lock_guard<std::mutex> lock(clientsMutex);
      for(auto &live : clients)
        if(live.id == c.id) live.pos = pos;
    }
  }
}

static void rxSetTime(const String &arg)
{
  // "time <epoch ms>" from the browser, already corrected for half the round trip
  int64_t ms = atoll(arg.c_str());
  if(ms < 1700000000000LL) return;
  struct timeval tv;
  tv.tv_sec = ms / 1000;
  tv.tv_usec = (ms % 1000) * 1000;
  if(settimeofday(&tv, nullptr) == 0) clockTimeSynchronized();
}

static int rxModeIndex(const String &name)
{
  for(int i = 0; i < getTotalModes(); i++)
    if(name.equalsIgnoreCase(bandModeDesc[i])) return i;
  return -1;
}

static bool rxApply(const String &cmd)
{
  int sp = cmd.indexOf(' ');
  String key = sp < 0 ? cmd : cmd.substring(0, sp);
  String arg = sp < 0 ? String() : cmd.substring(sp + 1);
  arg.trim();

  if(key == "f")
  {
    // "f <Hz> [mode]": tune anywhere, switching band when needed
    int sp2 = arg.indexOf(' ');
    uint32_t hz = strtoul(arg.c_str(), nullptr, 10);
    int mode = sp2 > 0 ? rxModeIndex(arg.substring(sp2 + 1)) : -1;
    if(!hz) return false;
    const Band *band = getCurrentBand();
    if(mode < 0 && isFreqInBand(band, hz)) return applyFrequency(hz);
    return setVfoFrequency(vfoIdx, hz, mode);
  }
  if(key == "m")
  {
    int mode = rxModeIndex(arg);
    return mode >= 0 && setMode(mode);
  }
  if(key == "bw") return setBandwidthHz(strtoul(arg.c_str(), nullptr, 10));
  if(key == "vol")
  {
    int v = atoi(arg.c_str());
    doVolume(constrain(v, 0, 63) - volume);
    return true;
  }
  if(key == "band")
  {
    int idx = atoi(arg.c_str());
    if(idx < 0 || idx >= getTotalBands()) return false;
    selectBand(idx);
    prefsRequestSave(SAVE_CUR_BAND);
    return true;
  }
  if(key == "mute")
  {
    muteOn(MUTE_MAIN, arg == "1");
    return true;
  }
  if(key == "spk")
  {
    // Silence the speaker amplifier while the browser plays the audio
    speakerOff = arg == "0";
    if(!speakerOff) enableAmp();
    return true;
  }
  if(key == "time") { rxSetTime(arg); return true; }
  if(key == "dec") { decoderSetMode(arg.c_str()); return true; }
  if(key == "loc") { setMyLocator(arg.c_str()); return true; }
  return false;
}

int rxWebClients() { return ws.count(); }

bool rxWebTick()
{
  bool redraw = false;
  std::vector<String> pending;
  {
    std::lock_guard<std::mutex> lock(cmdMutex);
    pending.swap(commands);
  }
  for(auto &cmd : pending)
  {
    if(rxApply(cmd)) redraw = true;
    else
    {
      String err = "{\"t\":\"err\",\"msg\":\"Command failed: ";
      for(char ch : cmd) if(ch != '"' && ch != '\\') err += ch;
      err += "\"}";
      rxWebBroadcast(err.c_str());
    }
  }

  if(speakerOff && digitalRead(PIN_AMP_EN) == AMP_ENABLE_LEVEL)
    digitalWrite(PIN_AMP_EN, !AMP_ENABLE_LEVEL);

  redraw |= decoderTick();

  static uint32_t lastStatus = 0;
  uint32_t now = millis();
  if(ws.count() && now - lastStatus >= 250)
  {
    lastStatus = now;
    AudioStats a = audioStats();
    const Bandwidth *bw = getCurrentBandwidth();
    char buf[512];
    snprintf(buf, sizeof(buf),
      "{\"t\":\"st\",\"f\":%lu,\"m\":\"%s\",\"bi\":%d,\"band\":\"%s\",\"bw\":%lu,\"bwd\":\"%s\","
      "\"vol\":%u,\"mute\":%s,\"spk\":%s,\"rssi\":%u,\"snr\":%u,\"clk\":%s,\"utc\":%lld,"
      "\"adc\":{\"on\":%s,\"rms\":%.1f,\"min\":%u,\"max\":%u,\"err\":%lu,\"miss\":%lu},"
      "\"dec\":%s}",
      (unsigned long)currentFrequency, bandModeDesc[currentMode], bandIdx, getCurrentBand()->bandName,
      (unsigned long)bw->hz, bw->desc, volume, muteOn(MUTE_MAIN) ? "true" : "false",
      speakerOff ? "false" : "true", rssi, snr, clockAvailable() ? "true" : "false",
      (long long)time(nullptr),
      a.running ? "true" : "false", a.rmsDbfs, a.adcMin, a.adcMax,
      (unsigned long)a.errors, (unsigned long)a.missed, decoderStatusJson());
    ws.textAll(buf);
    ws.cleanupClients(4);
  }
  return redraw;
}

void rxWebInit(AsyncWebServer &server)
{
  ws.onEvent(rxOnEvent);
  server.addHandler(&ws);

  server.on("/rx", HTTP_GET, [](AsyncWebServerRequest *request) {
    AsyncWebServerResponse *response = request->beginResponse(200, "text/html", (const uint8_t *)PAGE_RX, strlen(PAGE_RX));
    response->addHeader("Cache-Control", "no-cache");
    request->send(response);
  });

  server.on("/api/decodes", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(200, "application/json", decoderHistoryJson());
  });

  // Decode log as CSV (FT8, FT4, WSPR), streamed in chunks
  server.on("/api/log.csv", HTTP_GET, [](AsyncWebServerRequest *request) {
    struct State { size_t idx = 0; bool header = false; String pending; };
    auto st = std::make_shared<State>();
    AsyncWebServerResponse *response = request->beginChunkedResponse("text/csv",
      [st](uint8_t *buffer, size_t maxLen, size_t) -> size_t {
        size_t out = 0;
        while(out < maxLen)
        {
          if(!st->pending.length())
          {
            if(!st->header)
            {
              st->header = true;
              st->pending = "date,time_utc,mode,freq_hz,snr_db,dt_s,audio_hz,message,call,grid,country,km,azimuth\r\n";
            }
            else
            {
              LogEntry e;
              if(!decoderLogGet(st->idx++, e)) break;
              time_t t = e.epoch;
              struct tm tm;
              gmtime_r(&t, &tm);
              char call[13], grid[7];
              messageStation(e.msg, call, grid);
              int km = 0, az = 0;
              bool geo = grid[0] && *myLocator() && gridDistance(myLocator(), grid, &km, &az);
              char line[200];
              snprintf(line, sizeof(line), "%04d-%02d-%02d,%02d:%02d:%02d,%s,%lu,%d,%.1f,%u,\"%s\",%s,%s,%s,%s,%s\r\n",
                       tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec,
                       e.mode == DEC_FT4 ? "FT4" : e.mode == DEC_WSPR ? "WSPR" : e.mode == DEC_JS8 ? "JS8" : "FT8",
                       (unsigned long)e.freq, e.snr, e.dt10 / 10.0f, e.df, e.msg, call, grid,
                       call[0] ? callCountry(call) : "", geo ? String(km).c_str() : "", geo ? String(az).c_str() : "");
              st->pending = line;
            }
          }
          size_t n = min(maxLen - out, (size_t)st->pending.length());
          memcpy(buffer + out, st->pending.c_str(), n);
          st->pending = st->pending.substring(n);
          out += n;
        }
        return out;
      });
    response->addHeader("Content-Disposition", "attachment; filename=\"goldenmini-decodes.csv\"");
    request->send(response);
  });

  // Text decoder log (CW, RTTY, PSK31, NAVTEX)
  server.on("/api/log.txt", HTTP_GET, [](AsyncWebServerRequest *request) {
    size_t total = decoderTextLogSize();
    if(!total) return request->send(200, "text/plain", "No CW/RTTY/PSK31/NAVTEX text received yet.\n");
    auto pos = std::make_shared<size_t>(0);
    AsyncWebServerResponse *response = request->beginResponse("text/plain", total,
      [pos](uint8_t *buffer, size_t maxLen, size_t) -> size_t {
        size_t n = decoderTextLogRead(*pos, (char *)buffer, maxLen);
        *pos += n;
        return n;
      });
    response->addHeader("Content-Disposition", "attachment; filename=\"goldenmini-text.txt\"");
    request->send(response);
  });

  server.on("/api/log/clear", HTTP_POST, [](AsyncWebServerRequest *request) {
    decoderLogClear();
    request->send(200, "text/plain", "ok");
  });

  // SSTV pictures received on the radio
  server.on("/api/images", HTTP_GET, [](AsyncWebServerRequest *request) {
    String s = "[";
    for(int i = 0; i < sstvImageCount(); i++)
    {
      const uint16_t *px;
      char info[48];
      int lines = 0;
      if(!sstvImageGet(i, &px, info, sizeof(info), &lines)) break;
      if(i) s += ',';
      s += "{\"i\":"; s += i; s += ",\"lines\":"; s += lines; s += ",\"info\":\""; s += info; s += "\"}";
    }
    s += ']';
    request->send(200, "application/json", s);
  });

  // One picture as a 24-bit BMP: /api/image.bmp?i=0 (0 = newest)
  server.on("/api/image.bmp", HTTP_GET, [](AsyncWebServerRequest *request) {
    int i = request->hasParam("i") ? request->getParam("i")->value().toInt() : 0;
    const uint16_t *px;
    int lines = 0;
    if(!sstvImageGet(i, &px, nullptr, 0, &lines)) return request->send(404, "text/plain", "No such picture");
    static constexpr uint32_t ROW = SSTV_W * 3, DATA = ROW * SSTV_H, TOTAL = 54 + DATA;
    uint8_t hdr[54] = { 'B', 'M' };
    uint32_t v;
    v = TOTAL; memcpy(hdr + 2, &v, 4);
    v = 54; memcpy(hdr + 10, &v, 4);
    v = 40; memcpy(hdr + 14, &v, 4);
    int32_t w = SSTV_W, h = SSTV_H; memcpy(hdr + 18, &w, 4); memcpy(hdr + 22, &h, 4);
    hdr[26] = 1; hdr[28] = 24;
    v = DATA; memcpy(hdr + 34, &v, 4);
    AsyncWebServerResponse *response = request->beginResponse("image/bmp", TOTAL,
      [hdr, i](uint8_t *buffer, size_t maxLen, size_t index) mutable -> size_t {
        const uint16_t *p;
        int ln;
        if(!sstvImageGet(i, &p, nullptr, 0, &ln)) return 0;
        size_t out = 0;
        while(out < maxLen && index + out < TOTAL)
        {
          size_t pos = index + out;
          if(pos < 54) { buffer[out++] = hdr[pos]; continue; }
          size_t d = pos - 54;
          int row = SSTV_H - 1 - (int)(d / ROW);        // BMP rows go bottom-up
          int col = (d % ROW) / 3, ch = (d % ROW) % 3;    // B, G, R
          uint16_t c = p[row * SSTV_W + col];
          uint8_t val = ch == 0 ? (c & 0x1F) << 3 : ch == 1 ? ((c >> 5) & 0x3F) << 2 : (c >> 11) << 3;
          buffer[out++] = val;
        }
        return out;
      });
    response->addHeader("Cache-Control", "no-cache");
    request->send(response);
  });

  // WEFAX chart as an 8-bit grey BMP: /api/fax.bmp
  server.on("/api/fax.bmp", HTTP_GET, [](AsyncWebServerRequest *request) {
    const uint8_t *px;
    int lines = 0;
    if(!faxImage(&px, &lines) || !lines) return request->send(404, "text/plain", "No WEFAX chart yet");
    uint32_t data = FAX_W * lines, total = 54 + 1024 + data;
    uint8_t hdr[54 + 1024] = { 'B', 'M' };
    uint32_t v;
    v = total; memcpy(hdr + 2, &v, 4);
    v = 54 + 1024; memcpy(hdr + 10, &v, 4);
    v = 40; memcpy(hdr + 14, &v, 4);
    int32_t w = FAX_W, h = -lines;   // top-down rows
    memcpy(hdr + 18, &w, 4); memcpy(hdr + 22, &h, 4);
    hdr[26] = 1; hdr[28] = 8;
    memcpy(hdr + 34, &data, 4);
    v = 256; memcpy(hdr + 46, &v, 4);
    for(int i = 0; i < 256; i++) { hdr[54 + i * 4] = hdr[55 + i * 4] = hdr[56 + i * 4] = i; }
    auto header = std::make_shared<std::vector<uint8_t>>(hdr, hdr + sizeof(hdr));
    AsyncWebServerResponse *response = request->beginResponse("image/bmp", total,
      [header, total, lines](uint8_t *buffer, size_t maxLen, size_t index) -> size_t {
        const uint8_t *p;
        int ln;
        if(!faxImage(&p, &ln) || ln < lines) return 0;
        size_t out = 0;
        while(out < maxLen && index + out < total)
        {
          size_t pos = index + out;
          if(pos < header->size()) { buffer[out++] = (*header)[pos]; continue; }
          size_t n = min(maxLen - out, (size_t)(total - pos));
          memcpy(buffer + out, p + (pos - header->size()), n);
          out += n;
        }
        return out;
      });
    response->addHeader("Content-Disposition", "attachment; filename=\"wefax.bmp\"");
    request->send(response);
  });

  // World land mask for the map (0.5 degree cells, 720 x 360 bits)
  server.on("/api/land.bin", HTTP_GET, [](AsyncWebServerRequest *request) {
    AsyncWebServerResponse *response = request->beginResponse(200, "application/octet-stream", LAND_BITS, sizeof(LAND_BITS));
    response->addHeader("Cache-Control", "max-age=86400");
    request->send(response);
  });

  // Raw capture download for checking the GPIO11 signal: /rx.wav?s=<seconds>
  server.on("/rx.wav", HTTP_GET, [](AsyncWebServerRequest *request) {
    int secs = request->hasParam("s") ? request->getParam("s")->value().toInt() : 10;
    secs = constrain(secs, 1, 30);
    if(!audioCaptureRunning())
      return request->send(409, "text/plain", "Start audio in the /rx page first.");
    uint32_t n = secs * AUDIO_RATE;
    uint32_t start = audioWritePos() - n;
    uint8_t hdr[44] = {'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,1,0};
    uint32_t rate = AUDIO_RATE, byteRate = AUDIO_RATE * 2, dataLen = n * 2, riffLen = 36 + dataLen;
    memcpy(hdr + 4, &riffLen, 4);
    memcpy(hdr + 24, &rate, 4);
    memcpy(hdr + 28, &byteRate, 4);
    hdr[32] = 2; hdr[34] = 16;
    memcpy(hdr + 36, "data", 4);
    memcpy(hdr + 40, &dataLen, 4);
    AsyncWebServerResponse *response = request->beginResponse("audio/wav", 44 + dataLen,
      [hdr, start, n](uint8_t *buffer, size_t maxLen, size_t index) mutable -> size_t {
        size_t done = 0;
        if(index < 44)
        {
          size_t k = min(maxLen, (size_t)(44 - index));
          memcpy(buffer, hdr + index, k);
          return k;
        }
        size_t sampleIdx = (index - 44) / 2;
        if(sampleIdx >= n) return 0;
        uint32_t pos = start + sampleIdx;
        int16_t tmp[256];
        size_t want = min((size_t)(n - sampleIdx), min(maxLen / 2, (size_t)256));
        done = audioRead(pos, tmp, want) * 2;
        memcpy(buffer, tmp, done);
        return done;
      });
    response->addHeader("Content-Disposition", "attachment; filename=\"gpio11.wav\"");
    request->send(response);
  });

  xTaskCreatePinnedToCore(rxStreamLoop, "rx-stream", 4096, nullptr, 3, &streamTask, 0);
}
