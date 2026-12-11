// CW, RTTY, PSK31 and NAVTEX decoders for the GPIO11 receiver audio.
// Written for this firmware. Code tables (Morse, ITA2, Varicode, CCIR 476)
// follow the published standards.

#include "TextDecoders.h"
#include "src/ft8/kiss_fftr.h"

#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <initializer_list>

static constexpr float PI2 = 6.283185307f;

//
// Building blocks
//
struct Biquad
{
  float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
  void lowpass(float fc, float fs, float q = 0.7071f)
  {
    float w = tanf(3.14159265f * fc / fs), n = 1 / (1 + w / q + w * w);
    b0 = w * w * n; b1 = 2 * b0; b2 = b0;
    a1 = 2 * (w * w - 1) * n; a2 = (1 - w / q + w * w) * n;
  }
  float run(float x) { float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
};

// Complex mixer with a 4th-order lowpass on I and Q
struct Channel
{
  float phase = 0, step = 0;
  Biquad i1, i2, q1, q2;
  float re = 0, im = 0;
  void setup(float freq, float bw, float fs)
  {
    step = PI2 * freq / fs;
    i1.lowpass(bw, fs); i2 = i1; q1 = i1; q2 = i1;
  }
  void retune(float freq, float fs) { step = PI2 * freq / fs; }
  void run(float x)
  {
    phase += step;
    if(phase > PI2) phase -= PI2;
    re = i2.run(i1.run(x * cosf(phase)));
    im = q2.run(q1.run(-x * sinf(phase)));
  }
  float mag2() const { return re * re + im * im; }
};

// Averaged power spectrum for finding tones (2048-point, 5.9 Hz bins at 12 kHz)
class ToneFinder
{
public:
  static constexpr int N = 2048;
  ToneFinder(int fs) : fs(fs)
  {
    cfg = kiss_fftr_alloc(N, 0, nullptr, nullptr);
    buf = (float *)calloc(N, sizeof(float));
    spec = (float *)calloc(N / 2, sizeof(float));
    out = (kiss_fft_cpx *)malloc(sizeof(kiss_fft_cpx) * (N / 2 + 1));
    tmp = (float *)malloc(sizeof(float) * N);
  }
  ~ToneFinder() { free(cfg); free(buf); free(spec); free(out); free(tmp); }
  bool ok() const { return cfg && buf && spec && out && tmp; }

  // Returns true each time a new averaged spectrum is ready
  bool push(float x)
  {
    buf[fill++] = x;
    if(fill < N) return false;
    fill = 0;
    for(int i = 0; i < N; i++) tmp[i] = buf[i] * (0.5f - 0.5f * cosf(PI2 * i / (N - 1)));
    kiss_fftr(cfg, tmp, out);
    for(int i = 0; i < N / 2; i++)
    {
      float p = out[i].r * out[i].r + out[i].i * out[i].i;
      spec[i] = frames ? spec[i] * 0.6f + p * 0.4f : p;
    }
    frames++;
    return true;
  }
  float binHz() const { return (float)fs / N; }
  float power(float hz) const
  {
    int b = (int)lrintf(hz / binHz());
    if(b < 1 || b >= N / 2 - 1) return 0;
    return spec[b - 1] + spec[b] + spec[b + 1];
  }
  // Median power in a range, used as the noise reference
  float noise(float lo, float hi) const
  {
    int a = (int)(lo / binHz()), b = (int)(hi / binHz());
    int n = b - a;
    if(n < 3) return 1e-12f;
    float *v = (float *)malloc(sizeof(float) * n);
    for(int i = 0; i < n; i++) v[i] = spec[a + i];
    // partial selection for the median
    for(int i = 0; i <= n / 2; i++)
      for(int j = i + 1; j < n; j++)
        if(v[j] < v[i]) { float t = v[i]; v[i] = v[j]; v[j] = t; }
    float m = v[n / 2];
    free(v);
    return m * 3 + 1e-12f;   // three bins, like power()
  }
  // Strongest tone in [lo, hi], refined with a parabolic fit. Returns SNR (linear).
  float peak(float lo, float hi, float *freq) const
  {
    int a = (int)(lo / binHz()), b = (int)(hi / binHz());
    int best = a;
    for(int i = a; i <= b; i++) if(spec[i] > spec[best]) best = i;
    float y0 = spec[best - 1], y1 = spec[best], y2 = spec[best + 1];
    float d = (y0 - 2 * y1 + y2) != 0 ? 0.5f * (y0 - y2) / (y0 - 2 * y1 + y2) : 0;
    *freq = (best + d) * binHz();
    return power(*freq) / noise(lo, hi);
  }
private:
  int fs, fill = 0, frames = 0;
  kiss_fftr_cfg cfg;
  float *buf, *spec, *tmp;
  kiss_fft_cpx *out;
};

//
// CW (Morse) with automatic tone and speed
//
static const struct { const char *code; char ch; } MORSE[] =
{
  {".-",'A'},{"-...",'B'},{"-.-.",'C'},{"-..",'D'},{".",'E'},{"..-.",'F'},{"--.",'G'},{"....",'H'},
  {"..",'I'},{".---",'J'},{"-.-",'K'},{".-..",'L'},{"--",'M'},{"-.",'N'},{"---",'O'},{".--.",'P'},
  {"--.-",'Q'},{".-.",'R'},{"...",'S'},{"-",'T'},{"..-",'U'},{"...-",'V'},{".--",'W'},{"-..-",'X'},
  {"-.--",'Y'},{"--..",'Z'},{"-----",'0'},{".----",'1'},{"..---",'2'},{"...--",'3'},{"....-",'4'},
  {".....",'5'},{"-....",'6'},{"--...",'7'},{"---..",'8'},{"----.",'9'},{".-.-.-",'.'},{"--..--",','},
  {"..--..",'?'},{"-..-.",'/'},{"-...-",'='},{".-.-.",'+'},{"-....-",'-'},{".----.",'\''},{"---...",':'},
  {"-.--.",'('},{"-.--.-",')'},{".--.-.",'@'},{"...-.-",'*'},
};

class CwDecoder : public TextDecoder
{
public:
  CwDecoder(int fs) : fs(fs), finder(fs)
  {
    ch.setup(freq, 50, fs);
    msPerSample = 1000.0f / fs;
  }
  void process(const int16_t *x, size_t n) override
  {
    for(size_t k = 0; k < n; k++)
    {
      float s = x[k] / 32768.0f;
      if(finder.ok() && finder.push(s)) retune();
      ch.run(s);
      acc += sqrtf(ch.mag2());
      if(++accN < fs / 1000) continue;
      tick(acc / accN);
      acc = 0; accN = 0;
    }
  }
  void info(char *buf, size_t len) const override
  {
    snprintf(buf, len, "%d WPM  %d Hz", dot > 0 ? (int)lrintf(1200.0f / dot) : 0, (int)lrintf(freq));
  }
private:
  void retune()
  {
    float f;
    float snr = finder.peak(300, 1500, &f);
    if(snr < 8) return;
    if(fabsf(f - freq) > 12) { if(++moveVotes >= 2) { freq = f; ch.retune(freq, fs); moveVotes = 0; } }
    else moveVotes = 0;
  }
  // 1 ms envelope ticks
  void tick(float e)
  {
    // Peak and noise trackers for an adaptive threshold
    peakLvl = e > peakLvl ? e : peakLvl * 0.9985f;
    if(e < noiseLvl) noiseLvl = noiseLvl * 0.9f + e * 0.1f;
    else noiseLvl += (e - noiseLvl) * 0.0008f;
    bool signal = peakLvl > noiseLvl * 3;
    float hi = noiseLvl + 0.55f * (peakLvl - noiseLvl), lo = noiseLvl + 0.40f * (peakLvl - noiseLvl);
    bool on = keyed ? (e > lo) : (e > hi);
    if(!signal) on = false;

    if(on != keyed)
    {
      if(keyed) element(runMs);      // mark ended
      keyed = on;
      runMs = 0;
    }
    runMs++;
    if(!keyed)
    {
      if(sym[0] && runMs > dot * 2.2f) flushChar();
      if(!spaced && runMs > dot * 5.5f && wroteSomething) { put(' '); spaced = true; }
    }
  }
  void element(int ms)
  {
    if(ms < 8) return;   // glitch
    // Learn the dot length from the shorter elements
    if(ms < dot * 2) { dot = dot * 0.8f + ms * 0.2f; append('.'); }
    else { dot = dot * 0.85f + (ms / 3.0f) * 0.15f; append('-'); }
    if(dot < 15) dot = 15;
    if(dot > 250) dot = 250;
  }
  void append(char c)
  {
    size_t l = strlen(sym);
    if(l < sizeof(sym) - 1) { sym[l] = c; sym[l + 1] = 0; }
  }
  void flushChar()
  {
    char out = '*';
    for(auto &m : MORSE) if(!strcmp(m.code, sym)) { out = m.ch; break; }
    put(out);
    sym[0] = 0;
    spaced = false;
    wroteSomething = true;
  }

  int fs;
  ToneFinder finder;
  Channel ch;
  float freq = 700, msPerSample;
  float acc = 0; int accN = 0;
  float peakLvl = 0, noiseLvl = 1;
  bool keyed = false, spaced = true, wroteSomething = false;
  int runMs = 0, moveVotes = 0;
  float dot = 80;               // ms, 15 WPM start
  char sym[10] = {0};
};

//
// FSK demodulator shared by RTTY and NAVTEX
//
class FskDemod
{
public:
  void setup(float center, float shift, float baud, int fs)
  {
    this->fs = fs; this->center = center; this->shift = shift;
    float bw = baud * 0.8f;
    hiCh.setup(center + shift / 2, bw, fs);
    loCh.setup(center - shift / 2, bw, fs);
  }
  void retune(float c)
  {
    center = c;
    hiCh.retune(center + shift / 2, fs);
    loCh.retune(center - shift / 2, fs);
  }
  // Positive when the higher tone dominates; normalised to -1..1
  float run(float x)
  {
    hiCh.run(x); loCh.run(x);
    float h = sqrtf(hiCh.mag2()), l = sqrtf(loCh.mag2());
    return (h - l) / (h + l + 1e-9f);
  }
  float center = 1000, shift = 170;
private:
  int fs = 12000;
  Channel hiCh, loCh;
};

//
// RTTY: 45.45/50 baud, 170/450 Hz shift, normal or reversed, chosen automatically
//
static const char ITA2_LTRS[32] = { 0,'E','\n','A',' ','S','I','U','\r','D','R','J','N','F','C','K',
                                    'T','Z','L','W','H','Y','P','Q','O','B','G', 0 ,'M','X','V', 0 };
static const char ITA2_FIGS[32] = { 0,'3','\n','-',' ','\'','8','7','\r','$','4', 0 ,',','!',':','(',
                                    '5','"',')','2','#','6','0','1','9','?','&', 0 ,'.','/',';', 0 };

class Uart
{
public:
  void setup(float baud, int fs, bool reverse) { spb = fs / baud; rev = reverse; }
  // d > 0 means mark (after polarity). Returns a 5-bit code or -1.
  int run(float d)
  {
    bool mark = rev ? d < 0 : d > 0;
    switch(state)
    {
      case 0:   // idle: wait for the start bit edge
        if(!mark && lastMark) { state = 1; t = 0; }
        break;
      case 1:   // inside the start bit, check its middle
        if(++t >= spb * 0.5f)
        {
          if(mark) state = 0;
          else { state = 2; t = 0; bit = 0; code = 0; }
        }
        break;
      case 2:   // data bits sampled at their centres
        if(++t >= spb)
        {
          t -= spb;
          conf = conf * 0.995f + 0.005f * fabsf(d);
          if(mark) code |= 1 << bit;
          if(++bit == 5) state = 3;
        }
        break;
      case 3:   // stop bit
        if(++t >= spb)
        {
          state = 0;
          lastMark = mark;
          quality = quality * 0.97f + (mark ? 0.03f : 0);
          return mark ? code : -1;
        }
        break;
    }
    lastMark = mark;
    return -1;
  }
  float quality = 0, conf = 0;
  // Bits sampled mid-symbol are decisive; a wrong speed samples near edges
  float score() const { return quality * conf; }
  bool figs = false;
private:
  float spb = 264, t = 0;
  bool rev = false, lastMark = true;
  int state = 0, bit = 0, code = 0;
};

class RttyDecoder : public TextDecoder
{
public:
  RttyDecoder(int fs) : fs(fs), finder(fs) { configure(1000, 170); }
  void process(const int16_t *x, size_t n) override
  {
    for(size_t k = 0; k < n; k++)
    {
      float s = x[k] / 32768.0f;
      if(finder.ok() && finder.push(s)) retune();
      float d = demod.run(s);
      for(int u = 0; u < 4; u++)
      {
        int code = uarts[u].run(d);
        if(code < 0) continue;
        // Print from the variant that frames most cleanly
        if(u == best) decode(uarts[u], code);
        else track(uarts[u], code);
      }
      if(++since > fs / 2)
      {
        since = 0;
        int b = best;
        for(int u = 0; u < 4; u++) if(uarts[u].score() > uarts[b].score() * 1.1f) b = u;
        best = b;
      }
    }
  }
  void info(char *buf, size_t len) const override
  {
    snprintf(buf, len, "%s Bd %d Hz %s  %d Hz", (best & 1) ? "50" : "45.45", (int)demod.shift,
             (best & 2) ? "REV" : "NOR", (int)lrintf(demod.center));
  }
private:
  void configure(float center, float shift)
  {
    demod.setup(center, shift, 50, fs);
    // 0: 45.45 normal, 1: 50 normal, 2: 45.45 reversed, 3: 50 reversed.
    // Normal = mark on the higher audio tone (LSB convention); USB listeners usually need REV.
    uarts[0].setup(45.45f, fs, false);
    uarts[1].setup(50.0f, fs, false);
    uarts[2].setup(45.45f, fs, true);
    uarts[3].setup(50.0f, fs, true);
  }
  void retune()
  {
    // Look for a pair of tones 170 or 450 Hz apart
    float bestScore = 0, bestC = demod.center, bestShift = demod.shift;
    for(float shift : { 170.0f, 450.0f })
      for(float c = 400 + shift / 2; c < 2600 - shift / 2; c += finder.binHz())
      {
        float s = fminf(finder.power(c - shift / 2), finder.power(c + shift / 2));
        if(s > bestScore) { bestScore = s; bestC = c; bestShift = shift; }
      }
    float noise = finder.noise(300, 2800);
    if(bestScore < noise * 6) return;
    if(bestShift != demod.shift) configure(bestC, bestShift);
    else if(fabsf(bestC - demod.center) > 8) demod.retune(bestC);
  }
  void track(Uart &u, int code)
  {
    if(code == 31) u.figs = false;
    else if(code == 27) u.figs = true;
  }
  void decode(Uart &u, int code)
  {
    if(code == 31) { u.figs = false; return; }
    if(code == 27) { u.figs = true; return; }
    if(code == 4 && u.figs) u.figs = false;   // unshift on space
    char c = u.figs ? ITA2_FIGS[code] : ITA2_LTRS[code];
    if(c == '\r') return;
    if(c) put(c);
  }
  int fs;
  ToneFinder finder;
  FskDemod demod;
  Uart uarts[4];
  int best = 2, since = 0;
};

//
// PSK31 (BPSK, Varicode) with automatic carrier and AFC
//
static const char *const VARICODE[128] =
{
  "1010101011","1011011011","1011101101","1101110111","1011101011","1101011111","1011101111","1011111101",
  "1011111111","11101111","11101","1101101111","1011011101","11111","1101110101","1110101011",
  "1011110111","1011110101","1110101101","1110101111","1101011011","1101101011","1101101101","1101010111",
  "1101111011","1101111101","1110110111","1101010101","1101011101","1110111011","1011111011","1101111111",
  "1","111111111","101011111","111110101","111011011","1011010101","1010111011","101111111",
  "11111011","11110111","101101111","111011111","1110101","110101","1010111","110101111",
  "10110111","10111101","11101101","11111111","101110111","101011011","101101011","110101101",
  "110101011","110110111","11110101","110111101","111101101","1010101","111010111","1010101111",
  "1010111101","1111101","11101011","10101101","10110101","1110111","11011011","11111101",
  "101010101","1111111","111111101","101111101","11010111","10111011","11011101","10101011",
  "11010101","111011101","10101111","1101111","1101101","101010111","110110101","101011101",
  "101110101","101111011","1010101101","111110111","111101111","111111011","1010111111","101101101",
  "1011011111","1011","1011111","101111","101101","11","111101","1011011",
  "101011","1101","111101011","10111111","11011","111011","1111","111",
  "111111","110111111","10101","10111","101","110111","1111011","1101011",
  "11011111","1011101","111010101","1010110111","110111011","1010110101","1011010111","1110110101",
};

class PskDecoder : public TextDecoder
{
public:
  PskDecoder(int fs) : fs(fs), finder(fs)
  {
    decim = fs / 500;               // 500 Hz -> 16 samples per symbol
    ch.setup(freq, 45, fs);
  }
  void process(const int16_t *x, size_t n) override
  {
    for(size_t k = 0; k < n; k++)
    {
      float s = x[k] / 32768.0f;
      if(finder.ok() && finder.push(s)) retune();
      ch.run(s);
      if(++dc < decim) continue;
      dc = 0;
      sample(ch.re, ch.im);
    }
  }
  void info(char *buf, size_t len) const override
  {
    snprintf(buf, len, "BPSK31  %d Hz%s", (int)lrintf(freq), level > 0.2f ? "" : "  (no signal)");
  }
private:
  void retune()
  {
    float f;
    float snr = finder.peak(300, 2700, &f);
    if(snr < 6) return;
    // Jump only for a clearly different signal; small offsets are handled by the AFC
    if(fabsf(f - freq) > 15) { if(++votes >= 2) { freq = f; ch.retune(freq, fs); votes = 0; } }
    else votes = 0;
  }
  void sample(float re, float im)
  {
    // Symbol timing: energy per phase of the 16-sample symbol
    float m = re * re + im * im;
    energy[phase] = energy[phase] * 0.97f + m * 0.03f;
    hist[phase][0] = re; hist[phase][1] = im;
    avgMag = avgMag * 0.999f + sqrtf(m) * 0.001f;
    if(++phase < 16) return;
    phase = 0;

    int best = 0;
    for(int i = 1; i < 16; i++) if(energy[i] > energy[best]) best = i;
    float zr = hist[best][0], zi = hist[best][1];

    // Differential detection
    float dr = zr * pr + zi * pi, di = zi * pr - zr * pi;
    pr = zr; pi = zi;
    float dphi = atan2f(di, dr);
    bool bit = fabsf(dphi) < 1.5708f;
    float err = bit ? dphi : (dphi > 0 ? dphi - 3.14159f : dphi + 3.14159f);
    level = level * 0.95f + (sqrtf(zr * zr + zi * zi) > avgMag * 0.5f ? 0.05f : 0);
    // AFC: residual rotation per symbol -> frequency error
    if(level > 0.5f)
    {
      freq += err * 31.25f / PI2 * 0.15f;
      ch.retune(freq, fs);
    }
    varicodeBit(bit);
  }
  void varicodeBit(bool b)
  {
    if(b) { if(len < 14) bits[len++] = '1'; zeros = 0; return; }
    if(++zeros == 1) { if(len < 14) bits[len++] = '0'; return; }
    // Two zeros end a character; drop the first zero we stored
    if(len > 1)
    {
      bits[len - 1] = 0;
      for(int c = 0; c < 128; c++)
        if(!strcmp(VARICODE[c], bits))
        {
          if(c == '\n' || (c >= 32 && c < 127)) put((char)c);
          break;
        }
    }
    len = 0;
    bits[0] = 0;
  }
  int fs, decim, dc = 0, phase = 0, votes = 0;
  ToneFinder finder;
  Channel ch;
  float freq = 1000, energy[16] = {0}, hist[16][2] = {{0}}, pr = 1, pi = 0, avgMag = 0, level = 0;
  char bits[16] = {0};
  int len = 0, zeros = 0;
};

//
// NAVTEX / SITOR-B: 100 baud FSK 170 Hz, CCIR 476 with time-diversity FEC
//
static int ccirLetters[128], ccirFigures[128];
static void ccirInit()
{
  static bool done = false;
  if(done) return;
  done = true;
  for(int i = 0; i < 128; i++) ccirLetters[i] = ccirFigures[i] = -1;
  static const struct { uint8_t code; char l, f; } T[] = {
    {0x47,'A','-'},{0x72,'B','?'},{0x1D,'C',':'},{0x53,'D','$'},{0x56,'E','3'},{0x1B,'F','!'},
    {0x35,'G','&'},{0x69,'H','#'},{0x4D,'I','8'},{0x17,'J','\''},{0x1E,'K','('},{0x65,'L',')'},
    {0x39,'M','.'},{0x59,'N',','},{0x71,'O','9'},{0x2D,'P','0'},{0x2E,'Q','1'},{0x55,'R','4'},
    {0x4B,'S','\''},{0x74,'T','5'},{0x4E,'U','7'},{0x3C,'V','='},{0x27,'W','2'},{0x3A,'X','/'},
    {0x2B,'Y','6'},{0x63,'Z','+'},{0x5C,' ',' '},{0x78,'\r','\r'},{0x6C,'\n','\n'},
  };
  for(auto &t : T) { ccirLetters[t.code] = t.l; ccirFigures[t.code] = t.f; }
}
static constexpr int C476_LTRS = 0x5A, C476_FIGS = 0x36, C476_ALPHA = 0x0F, C476_BETA = 0x33,
                     C476_REP = 0x66, C476_BLK = 0x6A;
static inline bool ccirValid(int c)
{
  return __builtin_popcount(c & 0x7F) == 4;
}

class NavtexDecoder : public TextDecoder
{
public:
  NavtexDecoder(int fs) : fs(fs), finder(fs)
  {
    ccirInit();
    spb = fs / 100.0f;
    demod.setup(1000, 170, 100, fs);
  }
  void process(const int16_t *x, size_t n) override
  {
    for(size_t k = 0; k < n; k++)
    {
      float s = x[k] / 32768.0f;
      if(finder.ok() && finder.push(s)) retune();
      float d = demod.run(s);
      // Clock recovery: nudge the bit phase towards observed transitions
      bool b = d > 0;
      if(b != prevBit)
      {
        // Transitions belong on the integrate-and-dump boundaries (t = 0)
        float err = t < spb / 2 ? t : t - spb;
        t -= err * 0.1f;
        if(t < 0) t += spb;
        prevBit = b;
      }
      sum += d;
      if(++t >= spb)
      {
        t -= spb;
        bitIn(sum > 0);
        sum = 0;
      }
    }
  }
  void info(char *buf, size_t len) const override
  {
    snprintf(buf, len, "SITOR-B %s  %d Hz", synced ? "sync" : "searching", (int)lrintf(demod.center));
  }
private:
  void retune()
  {
    float bestScore = 0, bestC = demod.center;
    for(float c = 485; c < 2515; c += finder.binHz())
    {
      float s = fminf(finder.power(c - 85), finder.power(c + 85));
      if(s > bestScore) { bestScore = s; bestC = c; }
    }
    if(bestScore > finder.noise(300, 2800) * 6 && fabsf(bestC - demod.center) > 8) demod.retune(bestC);
  }

  // Bit history for character alignment
  void bitIn(bool b)
  {
    // NAVTEX mark is the lower tone (B = 1 on the higher frequency in USB is inverted)
    for(int p = 0; p < 2; p++)
    {
      bool v = p ? !b : b;
      shift[p] = ((shift[p] << 1) | v) & 0x7F;
    }
    bitCount++;
    // Score both polarities and all 7 alignments on the last 70 bits
    for(int p = 0; p < 2; p++)
    {
      hist[p][bitCount % 7] = (hist[p][bitCount % 7] << 1) | ccirValid(shift[p]);
    }
    if(!synced || bitCount % 70 == 0) chooseAlignment();
    if(synced && bitCount % 7 == align) charIn(shift[pol]);
  }
  void chooseAlignment()
  {
    int bestP = 0, bestA = 0, bestS = -1;
    for(int p = 0; p < 2; p++)
      for(int a = 0; a < 7; a++)
      {
        int s = __builtin_popcount(hist[p][a] & 0x3FF);   // last 10 characters
        if(s > bestS) { bestS = s; bestP = p; bestA = a; }
      }
    if(bestS >= 8)
    {
      if(!synced || bestP != pol || bestA != align) { pol = bestP; align = bestA; synced = true; nchars = 0; }
    }
    else if(bestS < 5) synced = false;
  }

  // FEC: every character is sent twice (DX and RX); find which slot pairs
  // repeat (phase and delay) and fill errors from the copy.
  static constexpr int RING = 32;
  void charIn(int c)
  {
    ring[nchars % RING] = c;
    nchars++;
    // Learn the DX/RX structure from repetitions
    for(int d = 3; d <= 11; d++)
      for(int ph = 0; ph < 2; ph++)
        if(nchars > d)
        {
          int i = nchars - 1;          // newest is a candidate repeat of i-d
          if((i - d) % 2 != ph) continue;
          int a = ring[(i - d) % RING];
          bool rep = (a == c) && ccirValid(c) && c != C476_ALPHA && c != C476_REP;
          score[d][ph] = score[d][ph] * 0.98f + (rep ? 0.02f : 0);
        }
    float bs = 0;
    for(int d = 3; d <= 11; d++)
      for(int ph = 0; ph < 2; ph++)
        if(score[d][ph] > bs) { bs = score[d][ph]; delay = d; dxPhase = ph; }

    // Emit a DX character once its RX copy has arrived
    int i = nchars - 1;
    if(nchars > delay && (i - delay) % 2 == dxPhase)
    {
      int dx = ring[(i - delay) % RING], rx = c;
      int use = ccirValid(dx) ? dx : (ccirValid(rx) ? rx : -1);
      output(use);
    }
  }
  void output(int c)
  {
    if(c < 0) { put('_'); return; }
    if(c == C476_ALPHA || c == C476_BETA || c == C476_REP || c == C476_BLK) return;
    if(c == C476_LTRS) { figs = false; return; }
    if(c == C476_FIGS) { figs = true; return; }
    int ch = figs ? ccirFigures[c] : ccirLetters[c];
    if(ch == '\r' || ch < 0) return;
    put((char)ch);
  }

  int fs;
  ToneFinder finder;
  FskDemod demod;
  float spb, t = 0, sum = 0;
  bool prevBit = false, synced = false, figs = false;
  uint8_t shift[2] = {0};
  uint32_t hist[2][7] = {{0}};
  uint32_t bitCount = 0;
  int pol = 0, align = 0;
  int ring[RING] = {0};
  int nchars = 0, delay = 5, dxPhase = 0;
  float score[12][2] = {{0}};
};

TextDecoder *textDecoderCreate(int mode, int sampleRate)
{
  switch(mode)
  {
    case TXT_CW: return new CwDecoder(sampleRate);
    case TXT_RTTY: return new RttyDecoder(sampleRate);
    case TXT_PSK31: return new PskDecoder(sampleRate);
    case TXT_NAVTEX: return new NavtexDecoder(sampleRate);
    default: return nullptr;
  }
}
