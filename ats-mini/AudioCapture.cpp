#include "AudioCapture.h"

#include <Arduino.h>
#include <atomic>
#include <math.h>
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include <driver/gptimer.h>
#include <esp_adc/adc_oneshot.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

// The ESP32-S3 cannot run ADC2 in DMA mode, so the receiver audio on GPIO11
// (ADC2) is read one sample at a time. A hardware timer paces the reads at
// exactly 12 kHz on average (alternating 83/84 us periods), and wakes a
// high-priority task that does the actual conversion. Wi-Fi can briefly
// hold ADC2; a failed or missed read is filled by linear interpolation so the
// sample index always matches the timer tick count.

static int16_t *ring = nullptr;
static std::atomic<uint32_t> writePos{0};
static std::atomic<int> users{0};
static std::atomic<bool> running{false};
static bool available = true;

static gptimer_handle_t timer = nullptr;
static adc_oneshot_unit_handle_t adcHandle = nullptr;
static adc_channel_t adcChannel;
static TaskHandle_t samplerTask = nullptr;
static int64_t startTimeUs = 0;

// Fractional period accumulator, used only from the timer ISR.
static uint32_t periodAcc = 0;

// Stats (written by the sampler task, read elsewhere; tearing is harmless)
static volatile uint32_t statErrors = 0, statMissed = 0;
static volatile uint16_t statMin = 0, statMax = 0;
static volatile float statRms = -120.0f;

static bool IRAM_ATTR onTimer(gptimer_handle_t t, const gptimer_alarm_event_data_t *e, void *)
{
  periodAcc += 1000000;
  uint32_t period = periodAcc / AUDIO_RATE;
  periodAcc -= period * AUDIO_RATE;
  gptimer_alarm_config_t alarm = {};
  alarm.alarm_count = e->alarm_value + period;
  gptimer_set_alarm_action(t, &alarm);

  BaseType_t woken = pdFALSE;
  vTaskNotifyGiveFromISR(samplerTask, &woken);
  return woken == pdTRUE;
}

static inline void putSample(uint32_t &pos, float value)
{
  int v = (int)lrintf(value);
  if(v > 32767) v = 32767;
  if(v < -32768) v = -32768;
  ring[pos & (AUDIO_RING_SIZE - 1)] = (int16_t)v;
  pos++;
}

static void samplerLoop(void *)
{
  uint32_t pos = writePos.load();
  // DC blocking filter state
  float xPrev = 2048.0f, yPrev = 0.0f;
  bool primed = false;
  // Pending gap: ticks that produced no reading yet
  uint32_t gap = 0;
  float lastRaw = 2048.0f;
  // Stats window
  double sumSq = 0; uint32_t count = 0;
  uint16_t wMin = 4095, wMax = 0;

  for(;;)
  {
    uint32_t ticks = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100));
    if(!running.load())
    {
      // Stop requested: acknowledge and park until restarted
      vTaskSuspend(nullptr);
      pos = writePos.load();
      primed = false; gap = 0;
      continue;
    }
    if(!ticks) continue;
    if(ticks > 1) { statMissed = statMissed + (ticks - 1); gap += ticks - 1; }

    int raw = 0;
    if(adc_oneshot_read(adcHandle, adcChannel, &raw) != ESP_OK)
    {
      statErrors = statErrors + 1;
      gap++;
      // Never hold samples back for more than about 20 ms
      if(gap < 240) continue;
      raw = (int)lastRaw;
    }

    if(raw < wMin) wMin = raw;
    if(raw > wMax) wMax = raw;
    if(!primed) { xPrev = lastRaw = raw; primed = true; }

    // Emit interpolated samples for the gap, then the new one
    uint32_t steps = gap + 1;
    for(uint32_t i = 1; i <= steps; i++)
    {
      float x = lastRaw + (raw - lastRaw) * (float)i / steps;
      float y = x - xPrev + 0.995f * yPrev;      // ~10 Hz high-pass
      xPrev = x; yPrev = y;
      putSample(pos, y * 16.0f);                 // 12-bit to 16-bit scale
      sumSq += (double)y * y;
      count++;
    }
    gap = 0;
    lastRaw = raw;
    writePos.store(pos, std::memory_order_release);

    if(count >= AUDIO_RATE / 2)
    {
      float rms = sqrt(sumSq / count) * 16.0 / 32768.0;
      statRms = rms > 1e-6f ? 20.0f * log10f(rms) : -120.0f;
      statMin = wMin; statMax = wMax;
      sumSq = 0; count = 0; wMin = 4095; wMax = 0;
    }
  }
}

// The timer interrupt lands on the core that installs it. Install it from a
// short helper task on core 0 so neither the ISR nor the sampler task ever
// competes with the UI loop on core 1.
static gptimer_config_t timerCfg = {};
static bool timerOk = false;
static void installTimer(void *arg)
{
  TaskHandle_t caller = (TaskHandle_t)arg;
  timerOk = gptimer_new_timer(&timerCfg, &timer) == ESP_OK;
  if(timerOk)
  {
    gptimer_event_callbacks_t cbs = {};
    cbs.on_alarm = onTimer;
    timerOk = gptimer_register_event_callbacks(timer, &cbs, nullptr) == ESP_OK &&
              gptimer_enable(timer) == ESP_OK;
  }
  xTaskNotifyGive(caller);
  vTaskDelete(nullptr);
}

static uint32_t savedCpuMhz = 0;

static bool audioSetup()
{
  static bool ready = false;
  if(ready) return true;
  if(!available) return false;

  if(!ring) ring = (int16_t *)heap_caps_calloc(AUDIO_RING_SIZE, sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if(!ring) { available = false; return false; }

  adc_unit_t unit;
  if(adc_oneshot_io_to_channel(AUDIO_PIN, &unit, &adcChannel) != ESP_OK) { available = false; return false; }
  adc_oneshot_unit_init_cfg_t unitCfg = {};
  unitCfg.unit_id = unit;
  unitCfg.ulp_mode = ADC_ULP_MODE_DISABLE;
  if(adc_oneshot_new_unit(&unitCfg, &adcHandle) != ESP_OK) { available = false; return false; }
  adc_oneshot_chan_cfg_t chanCfg = {};
  chanCfg.atten = ADC_ATTEN_DB_12;
  chanCfg.bitwidth = ADC_BITWIDTH_12;
  if(adc_oneshot_config_channel(adcHandle, adcChannel, &chanCfg) != ESP_OK) { available = false; return false; }

  // Sampler on core 0 below Wi-Fi (23) and lwIP (18); the UI loop keeps core 1.
  if(xTaskCreatePinnedToCore(samplerLoop, "audio-adc", 4096, nullptr, 10, &samplerTask, 0) != pdPASS)
  { available = false; return false; }
  vTaskSuspend(samplerTask);

  timerCfg.clk_src = GPTIMER_CLK_SRC_DEFAULT;
  timerCfg.direction = GPTIMER_COUNT_UP;
  timerCfg.resolution_hz = 1000000;
  ulTaskNotifyTake(pdTRUE, 0);
  if(xTaskCreatePinnedToCore(installTimer, "audio-tmr", 3072, xTaskGetCurrentTaskHandle(), 5, nullptr, 0) != pdPASS)
  { available = false; return false; }
  ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
  if(!timerOk) { available = false; return false; }
  ready = true;
  return true;
}

bool audioCaptureAcquire()
{
  if(users.fetch_add(1) > 0) return running.load();
  // Sampling 12 kHz needs the full clock; the radio idles at 80 MHz
  if(getCpuFrequencyMhz() < 240)
  {
    savedCpuMhz = getCpuFrequencyMhz();
    setCpuFrequencyMhz(240);
  }
  if(!audioSetup())
  {
    users--;
    if(savedCpuMhz) { setCpuFrequencyMhz(savedCpuMhz); savedCpuMhz = 0; }
    return false;
  }

  // Continue the index clock: sample N is taken at startTimeUs + N/12000 s.
  gptimer_set_raw_count(timer, 0);
  gptimer_alarm_config_t alarm = {};
  alarm.alarm_count = 83;
  periodAcc = 1000000 - 83 * AUDIO_RATE;
  gptimer_set_alarm_action(timer, &alarm);
  startTimeUs = esp_timer_get_time() - (int64_t)writePos.load() * 1000000 / AUDIO_RATE;
  running = true;
  vTaskResume(samplerTask);
  gptimer_start(timer);
  return true;
}

void audioCaptureRelease()
{
  int prev = users.fetch_sub(1);
  if(prev <= 0) { users = 0; return; }
  if(prev > 1) return;
  running = false;
  if(timer) gptimer_stop(timer);
  if(samplerTask) xTaskNotifyGive(samplerTask);   // let it see the stop and suspend
  if(savedCpuMhz) { setCpuFrequencyMhz(savedCpuMhz); savedCpuMhz = 0; }
}

bool audioCaptureRunning() { return running.load(); }

uint32_t audioWritePos() { return writePos.load(std::memory_order_acquire); }

size_t audioRead(uint32_t &pos, int16_t *dst, size_t maxSamples, uint32_t *lost)
{
  if(lost) *lost = 0;
  if(!ring) return 0;
  uint32_t w = audioWritePos();
  uint32_t avail = w - pos;
  if(avail > AUDIO_RING_SIZE - AUDIO_RATE / 4)
  {
    // Reader fell behind the ring (or pos is from a previous run): resync
    uint32_t newPos = w - AUDIO_RATE / 10;
    if(lost) *lost = newPos - pos;
    pos = newPos;
    avail = w - pos;
  }
  size_t n = avail < maxSamples ? avail : maxSamples;
  for(size_t i = 0; i < n; i++)
    dst[i] = ring[(pos + i) & (AUDIO_RING_SIZE - 1)];
  pos += n;
  return n;
}

int64_t audioSampleTimeUs(uint32_t index)
{
  // Signed distance from the current write position keeps this wrap-safe.
  uint32_t w = audioWritePos();
  int32_t delta = (int32_t)(index - w);
  int64_t wTime = startTimeUs + (int64_t)w * 1000000 / AUDIO_RATE;
  return wTime + (int64_t)delta * 1000000 / AUDIO_RATE;
}

uint32_t audioSampleAt(int64_t timeUs)
{
  uint32_t w = audioWritePos();
  int64_t wTime = startTimeUs + (int64_t)w * 1000000 / AUDIO_RATE;
  int64_t delta = (timeUs - wTime) * AUDIO_RATE / 1000000;
  return w + (int32_t)delta;
}

AudioStats audioStats()
{
  AudioStats s;
  s.written = audioWritePos();
  s.errors = statErrors;
  s.missed = statMissed;
  s.adcMin = statMin;
  s.adcMax = statMax;
  s.rmsDbfs = statRms;
  s.running = running.load();
  s.available = available;
  return s;
}
