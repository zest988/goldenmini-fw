// WSPR decoder for the ATS Mini.
//
// Pipeline: mix the 1500 Hz audio window down to complex baseband at 375 Hz,
// build a quarter-symbol STFT, search time/frequency/drift for the 162-symbol
// sync pattern, refine each candidate on the baseband samples, then
// deinterleave and Fano-decode the K=32 r=1/2 convolutional code.
//
// Written for this firmware; protocol constants (sync vector, polynomials,
// interleaver, message packing) follow the published WSPR specification.

#include "Wspr.h"
#include "src/ft8/kiss_fft.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static const uint8_t SYNC[162] = {
  1,1,0,0,0,0,0,0,1,0,0,0,1,1,1,0,0,0,1,0,0,1,0,1,1,1,1,0,0,0,0,0,0,0,1,0,0,1,0,1,0,0,
  0,0,0,0,1,0,1,1,0,0,1,1,0,1,0,0,0,1,1,0,1,0,0,0,0,1,1,0,1,0,1,0,1,0,1,0,0,1,0,0,1,0,
  1,1,0,0,0,1,1,0,1,0,1,0,0,0,1,0,0,0,0,0,1,0,0,1,0,0,1,1,1,0,1,1,0,0,1,1,0,1,0,0,0,1,
  1,1,0,0,0,0,0,1,0,1,0,0,1,1,0,0,0,0,0,0,0,1,1,0,1,0,1,1,0,0,0,1,1,0,0,0
};

static constexpr uint32_t POLY0 = 0xF2D05351u;
static constexpr uint32_t POLY1 = 0xE4613C47u;

static constexpr int BB_RATE = 375;            // baseband sample rate
static constexpr int SYM = 256;                // samples per symbol at 375 Hz
static constexpr float TONE = 375.0f / 256.0f; // 1.4648 Hz tone spacing
static constexpr int NFFT = 512;               // half-tone STFT bins
static constexpr int HOP = 64;                 // quarter-symbol STFT step
static constexpr int BMAX = 150;               // STFT bins kept each side (~110 Hz)
static constexpr int NBINS = 2 * BMAX + 1;
static constexpr float BIN_HZ = 375.0f / NFFT;
static constexpr float CENTER_HZ = 1500.0f;

void (*wsprYield)() = nullptr;
static inline void yieldNow() { if(wsprYield) wsprYield(); }

static inline int parity32(uint32_t x)
{
  x ^= x >> 16; x ^= x >> 8; x ^= x >> 4; x ^= x >> 2; x ^= x >> 1;
  return x & 1;
}

static inline uint8_t bitrev8(uint8_t b)
{
  b = (b & 0xF0) >> 4 | (b & 0x0F) << 4;
  b = (b & 0xCC) >> 2 | (b & 0x33) << 2;
  b = (b & 0xAA) >> 1 | (b & 0x55) << 1;
  return b;
}

//
// Down-conversion: 12 kHz real -> 375 Hz complex centred on 1500 Hz.
// Two FIR stages (decimate by 8, then by 4). Returns the number of outputs.
//
static constexpr int L1 = 64, L2 = 64;

static void designLowpass(float *h, int n, float fc, float fs, bool blackman)
{
  float sum = 0;
  for(int i = 0; i < n; i++)
  {
    float m = i - (n - 1) / 2.0f;
    float x = 2.0f * fc / fs;
    float sinc = fabsf(m) < 1e-6f ? x : sinf((float)M_PI * x * m) / ((float)M_PI * m);
    float w = blackman
      ? 0.42f - 0.5f * cosf(2 * (float)M_PI * i / (n - 1)) + 0.08f * cosf(4 * (float)M_PI * i / (n - 1))
      : 0.5f - 0.5f * cosf(2 * (float)M_PI * i / (n - 1));
    h[i] = sinc * w;
    sum += h[i];
  }
  for(int i = 0; i < n; i++) h[i] /= sum;
}

static int downconvert(const int16_t *audio, uint32_t count, kiss_fft_cpx *out, int maxOut)
{
  float h1[L1], h2[L2];
  designLowpass(h1, L1, 300.0f, 12000.0f, false);
  designLowpass(h2, L2, 185.0f, 1500.0f, true);

  // e^{-j 2pi 1500 n / 12000} repeats every 8 samples
  static const float C8[8] = { 1, 0.70710678f, 0, -0.70710678f, -1, -0.70710678f, 0, 0.70710678f };
  static const float S8[8] = { 0, -0.70710678f, -1, -0.70710678f, 0, 0.70710678f, 1, 0.70710678f };

  // Stage 1 history ring (complex) and stage 2 history ring
  float r1[L1], i1[L1];
  float r2[L2], i2[L2];
  memset(r1, 0, sizeof(r1)); memset(i1, 0, sizeof(i1));
  memset(r2, 0, sizeof(r2)); memset(i2, 0, sizeof(i2));
  int p1 = 0, p2 = 0, k2 = 0, nOut = 0;

  for(uint32_t n = 0; n < count && nOut < maxOut; n++)
  {
    if((n & 8191) == 0) yieldNow();
    float x = audio[n] * (1.0f / 32768.0f);
    r1[p1] = x * C8[n & 7];
    i1[p1] = x * S8[n & 7];
    p1 = (p1 + 1) % L1;
    if((n & 7) != 7) continue;

    float yr = 0, yi = 0;
    for(int k = 0; k < L1; k++)
    {
      int idx = (p1 + k) % L1;            // oldest first
      yr += h1[k] * r1[idx];
      yi += h1[k] * i1[idx];
    }
    r2[p2] = yr; i2[p2] = yi;
    p2 = (p2 + 1) % L2;
    if(++k2 < 4) continue;
    k2 = 0;

    float zr = 0, zi = 0;
    for(int k = 0; k < L2; k++)
    {
      int idx = (p2 + k) % L2;
      zr += h2[k] * r2[idx];
      zi += h2[k] * i2[idx];
    }
    out[nOut].r = zr;
    out[nOut].i = zi;
    nOut++;
  }
  return nOut;
}

// Delay of the two FIR stages, in seconds
static const float FILTER_DELAY = (L1 - 1) / 2.0f / 12000.0f + (L2 - 1) / 2.0f / 1500.0f;

//
// Fano sequential decoder for the K=32 r=1/2 code (81 bits incl. 31-bit tail)
//
struct FanoNode
{
  uint32_t encstate;
  int gamma;
  int tm[2];
  int i;
};

static int fanoDecode(const uint8_t *symbols, int nbits, uint8_t *bits, const int mettab[2][256],
                      int delta, long maxCycles)
{
  FanoNode *nodes = (FanoNode *)calloc(nbits + 1, sizeof(FanoNode));
  if(!nodes) return -1;
  FanoNode *np = nodes, *last = nodes + nbits, *tail = nodes + nbits - 31;

  // Branch metrics for a node: symbols for bit 0 and bit 1 differ in both
  // parities because both polynomials have their LSB set.
  auto setMetrics = [&](FanoNode *node) {
    int idx = node - nodes;
    int lsym = (parity32(node->encstate & POLY0) << 1) | parity32(node->encstate & POLY1);
    const uint8_t s0 = symbols[2 * idx], s1 = symbols[2 * idx + 1];
    int m0 = mettab[(lsym >> 1) & 1][s0] + mettab[lsym & 1][s1];
    int sym1 = lsym ^ 3;
    int m1 = mettab[(sym1 >> 1) & 1][s0] + mettab[sym1 & 1][s1];
    if(node >= tail)
    {
      node->tm[0] = m0;
      node->tm[1] = -9999999;   // tail bits are zero
    }
    else if(m0 >= m1) { node->tm[0] = m0; node->tm[1] = m1; }
    else { node->tm[0] = m1; node->tm[1] = m0; node->encstate++; }
    node->i = 0;
  };

  np->encstate = 0;
  np->gamma = 0;
  setMetrics(np);
  int t = 0;
  long cycles;
  for(cycles = 0; cycles < maxCycles; cycles++)
  {
    int ngamma = np->gamma + np->tm[np->i];
    if(ngamma >= t)
    {
      if(np->gamma < t + delta)
        while(ngamma >= t + delta) t += delta;
      np[1].gamma = ngamma;
      np[1].encstate = np->encstate << 1;
      if(++np == last) break;
      setMetrics(np);
      continue;
    }
    for(;;)
    {
      if(np == nodes || np[-1].gamma < t)
      {
        t -= delta;
        if(np->i != 0) { np->i = 0; np->encstate ^= 1; }
        break;
      }
      if(--np < tail && np->i != 1)
      {
        np->i++;
        np->encstate ^= 1;
        break;
      }
    }
  }
  int ok = (np == last);
  if(ok)
  {
    // Node k holds its chosen bit in the LSB of its encoder state
    for(int k = 0; k < nbits; k++) bits[k] = nodes[k].encstate & 1;
  }
  int metric = ok ? last->gamma : 0;
  free(nodes);
  return ok ? (metric > 0 ? metric : 1) : 0;
}

static void encodeSymbols(const uint8_t *bits, uint8_t *channel)
{
  // Convolutional encode 81 bits and interleave into 162 channel bits
  uint8_t s[162];
  uint32_t reg = 0;
  for(int k = 0; k < 81; k++)
  {
    reg = (reg << 1) | bits[k];
    s[2 * k] = parity32(reg & POLY0);
    s[2 * k + 1] = parity32(reg & POLY1);
  }
  int i = 0;
  for(int j = 0; j < 256 && i < 162; j++)
  {
    uint8_t r = bitrev8((uint8_t)j);
    if(r < 162) channel[r] = s[i++];
  }
}

//
// Message unpacking (type 1: callsign, 4-character grid, power)
//
static bool unpackMessage(const uint8_t *bits, char *out, size_t outLen)
{
  uint32_t n = 0, m = 0;
  for(int k = 0; k < 28; k++) n = (n << 1) | bits[k];
  for(int k = 28; k < 50; k++) m = (m << 1) | bits[k];

  static const char CHARS[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ ";
  if(n >= 262177560u) return false;   // not a standard callsign
  char call[7];
  uint32_t v = n;
  call[5] = CHARS[v % 27 + 10]; v /= 27;
  call[4] = CHARS[v % 27 + 10]; v /= 27;
  call[3] = CHARS[v % 27 + 10]; v /= 27;
  call[2] = CHARS[v % 10];      v /= 10;
  call[1] = CHARS[v % 36];      v /= 36;
  if(v > 36) return false;
  call[0] = CHARS[v];
  call[6] = 0;

  int power = (int)(m & 127) - 64;
  uint32_t grid = m >> 7;
  if(grid >= 32400) return false;     // type 2/3 messages are not decoded
  if(power < 0 || power > 60) return false;
  int pm = power % 10;
  if(pm != 0 && pm != 3 && pm != 7) return false;

  int q = 179 - (int)(grid / 180);
  int r = grid % 180;
  int l1 = q / 10, l3 = q % 10, l2 = r / 10, l4 = r % 10;
  if(l1 < 0 || l1 > 17 || l2 < 0 || l2 > 17) return false;
  char loc[5] = { (char)('A' + l1), (char)('A' + l2), (char)('0' + l3), (char)('0' + l4), 0 };

  // Trim the padded callsign and sanity-check its shape
  const char *c = call;
  while(*c == ' ') c++;
  char trimmed[7];
  strncpy(trimmed, c, sizeof(trimmed));
  trimmed[6] = 0;
  for(int k = strlen(trimmed) - 1; k >= 0 && trimmed[k] == ' '; k--) trimmed[k] = 0;
  int len = strlen(trimmed);
  if(len < 3) return false;
  bool hasDigit = false;
  for(int k = 0; k < len; k++)
  {
    if(trimmed[k] == ' ') return false;
    if(trimmed[k] >= '0' && trimmed[k] <= '9') hasDigit = true;
  }
  if(!hasDigit) return false;

  snprintf(out, outLen, "%s %s %d", trimmed, loc, power);
  return true;
}

//
// Main entry point
//
struct Candidate
{
  float metric;
  int frame;      // STFT frame of symbol 0
  int bin;        // STFT bin (relative to centre) of tone 0 at mid-transmission
  int drift;      // total drift over the transmission, in half-tone bins
};

static float syncMetric(const float *P, int nframes, int l, int b0, int dd)
{
  float num = 0, den = 0;
  for(int i = 0; i < 162; i++)
  {
    int f = l + 4 * i;
    if(f >= nframes) return -1;
    int b = b0 + (int)lrintf(dd * (i - 80.5f) / 161.0f) + BMAX;
    if(b < 0 || b + 6 >= NBINS) return -1;
    const float *row = P + (size_t)f * NBINS + b;
    float p0 = row[0], p1 = row[2], p2 = row[4], p3 = row[6];
    float d = (p1 + p3) - (p0 + p2);
    num += SYNC[i] ? d : -d;
    den += p0 + p1 + p2 + p3;
  }
  return den > 0 ? num / den : 0;
}

// Tone powers of each symbol by direct correlation on the baseband samples
static void symbolPowers(const kiss_fft_cpx *bb, int nbb, float t0, float f0, float driftHz, float pw[162][4])
{
  for(int i = 0; i < 162; i++)
  {
    int start = (int)lrintf(t0 * BB_RATE) + i * SYM;
    float fd = f0 + driftHz * (i - 80.5f) / 161.0f;
    for(int k = 0; k < 4; k++)
    {
      float f = fd + k * TONE;
      float w = -2.0f * (float)M_PI * f / BB_RATE;
      float cr = cosf(w), ci = sinf(w);
      float pr = cosf(w * start), pi = sinf(w * start);
      float ar = 0, ai = 0;
      for(int n = 0; n < SYM; n++)
      {
        int idx = start + n;
        if(idx >= 0 && idx < nbb)
        {
          float xr = bb[idx].r, xi = bb[idx].i;
          ar += xr * pr - xi * pi;
          ai += xr * pi + xi * pr;
        }
        float npr = pr * cr - pi * ci;
        pi = pr * ci + pi * cr;
        pr = npr;
      }
      pw[i][k] = ar * ar + ai * ai;
    }
  }
}

static float symbolSyncScore(float pw[162][4])
{
  float num = 0, den = 0;
  for(int i = 0; i < 162; i++)
  {
    float d = (pw[i][1] + pw[i][3]) - (pw[i][0] + pw[i][2]);
    num += SYNC[i] ? d : -d;
    den += pw[i][0] + pw[i][1] + pw[i][2] + pw[i][3];
  }
  return den > 0 ? num / den : 0;
}

static void buildMetricTable(int mettab[2][256], float amp)
{
  // Soft symbol v = 128 + 64*s, s ~ N(+-amp, sigma^2) with amp^2 + sigma^2 = 1
  float sigma = sqrtf(fmaxf(1.0f - amp * amp, 0.05f));
  for(int v = 0; v < 256; v++)
  {
    float s = (v - 128) / 64.0f;
    float p1 = expf(-(s - amp) * (s - amp) / (2 * sigma * sigma));
    float p0 = expf(-(s + amp) * (s + amp) / (2 * sigma * sigma));
    float pa = 0.5f * (p0 + p1) + 1e-30f;
    float m1 = log2f(p1 / pa + 1e-30f) - 0.5f;
    float m0 = log2f(p0 / pa + 1e-30f) - 0.5f;
    mettab[1][v] = (int)lrintf(fmaxf(m1, -40.0f) * 10.0f);
    mettab[0][v] = (int)lrintf(fmaxf(m0, -40.0f) * 10.0f);
  }
}

int wsprDecode(const int16_t *audio, uint32_t count, int sampleRate, WsprSpot *spots, int maxSpots)
{
  if(sampleRate != 12000) return 0;

  int maxBB = count / 32 + 1;
  kiss_fft_cpx *bb = (kiss_fft_cpx *)malloc(sizeof(kiss_fft_cpx) * maxBB);
  if(!bb) return -1;
  int nbb = downconvert(audio, count, bb, maxBB);

  // Quarter-symbol STFT of 1-symbol rectangular windows, zero-padded to half-tone bins
  int nframes = (nbb - SYM) / HOP + 1;
  if(nframes < 4 * 162) { free(bb); return 0; }
  float *P = (float *)malloc(sizeof(float) * (size_t)nframes * NBINS);
  kiss_fft_cfg cfg = kiss_fft_alloc(NFFT, 0, nullptr, nullptr);
  kiss_fft_cpx *fin = (kiss_fft_cpx *)malloc(sizeof(kiss_fft_cpx) * NFFT);
  kiss_fft_cpx *fout = (kiss_fft_cpx *)malloc(sizeof(kiss_fft_cpx) * NFFT);
  if(!P || !cfg || !fin || !fout)
  {
    free(P); free(cfg); free(fin); free(fout); free(bb);
    return -1;
  }
  for(int l = 0; l < nframes; l++)
  {
    if((l & 31) == 0) yieldNow();
    memset(fin, 0, sizeof(kiss_fft_cpx) * NFFT);
    memcpy(fin, bb + l * HOP, sizeof(kiss_fft_cpx) * SYM);
    kiss_fft(cfg, fin, fout);
    float *row = P + (size_t)l * NBINS;
    for(int b = -BMAX; b <= BMAX; b++)
    {
      const kiss_fft_cpx &c = fout[(b + NFFT) % NFFT];
      row[b + BMAX] = c.r * c.r + c.i * c.i;
    }
  }
  free(fin); free(fout); free(cfg);

  // Noise floor per bin: median-ish estimate from a sample of the STFT
  float noise;
  {
    const int samples = 4001;
    float *tmp = (float *)malloc(sizeof(float) * samples);
    size_t total = (size_t)nframes * NBINS;
    for(int k = 0; k < samples; k++) tmp[k] = P[(size_t)k * 7919 % total];
    // nth_element by partial selection sort is too slow; use a simple quickselect
    int lo = 0, hi = samples - 1, kth = samples * 4 / 10;
    while(lo < hi)
    {
      float pivot = tmp[(lo + hi) / 2];
      int i = lo, j = hi;
      while(i <= j)
      {
        while(tmp[i] < pivot) i++;
        while(tmp[j] > pivot) j--;
        if(i <= j) { float s = tmp[i]; tmp[i] = tmp[j]; tmp[j] = s; i++; j--; }
      }
      if(kth <= j) hi = j; else if(kth >= i) lo = i; else break;
    }
    noise = tmp[kth] / 0.51f;   // 40th percentile of exponential -> mean
    free(tmp);
  }

  // Coarse search over start frame (0..4 s), tone-0 bin and drift
  static constexpr int MAXC = 16;
  Candidate cand[MAXC];
  int ncand = 0;
  int lmax = nframes - 4 * 161 - 1;
  if(lmax > 24) lmax = 24;
  float bestPerBin[NBINS];
  int bestL[NBINS], bestD[NBINS];
  for(int b0 = -BMAX; b0 <= BMAX - 6; b0++)
  {
    if((b0 & 7) == 0) yieldNow();
    float best = -1; int bl = 0, bd = 0;
    for(int dd = -2; dd <= 2; dd++)
      for(int l = 0; l <= lmax; l++)
      {
        float m = syncMetric(P, nframes, l, b0, dd);
        if(m > best) { best = m; bl = l; bd = dd; }
      }
    bestPerBin[b0 + BMAX] = best;
    bestL[b0 + BMAX] = bl;
    bestD[b0 + BMAX] = bd;
  }
  for(int b0 = -BMAX + 1; b0 <= BMAX - 7; b0++)
  {
    float m = bestPerBin[b0 + BMAX];
    if(m < 0.06f) continue;
    bool peak = true;
    for(int k = -3; k <= 3 && peak; k++)
      if(k && b0 + k >= -BMAX && b0 + k <= BMAX - 6 && bestPerBin[b0 + k + BMAX] > m) peak = false;
    if(!peak) continue;
    Candidate c = { m, bestL[b0 + BMAX], b0, bestD[b0 + BMAX] };
    // Insert into the list sorted by metric, keeping the strongest MAXC
    int pos = ncand;
    while(pos > 0 && cand[pos - 1].metric < m) pos--;
    if(pos >= MAXC) continue;
    int end = ncand < MAXC ? ncand : MAXC - 1;
    for(int k = end; k > pos; k--) cand[k] = cand[k - 1];
    cand[pos] = c;
    if(ncand < MAXC) ncand++;
  }

  // Deinterleave map: channel position of each coded bit
  static uint8_t chanPos[162];
  {
    int i = 0;
    for(int j = 0; j < 256 && i < 162; j++)
    {
      uint8_t r = bitrev8((uint8_t)j);
      if(r < 162) chanPos[i++] = r;
    }
  }

  int found = 0;
  static float pw[162][4];
  for(int c = 0; c < ncand && found < maxSpots; c++)
  {
    const Candidate &cd = cand[c];
    float t0c = cd.frame * (float)HOP / BB_RATE;
    float f0c = cd.bin * BIN_HZ;
    float driftHz = cd.drift * BIN_HZ;

    // Fine search around the coarse estimate
    float bestS = -1, bt = t0c, bf = f0c, bd = driftHz;
    for(int dtk = -2; dtk <= 2; dtk++)
      for(int dfk = -2; dfk <= 2; dfk++)
      {
        float t = t0c + dtk * (16.0f / BB_RATE);
        float f = f0c + dfk * (BIN_HZ / 3.0f);
        yieldNow();
        symbolPowers(bb, nbb, t, f, driftHz, pw);
        float s = symbolSyncScore(pw);
        if(s > bestS) { bestS = s; bt = t; bf = f; }
      }
    for(int ddk = -2; ddk <= 2; ddk++)
    {
      if(!ddk) continue;
      float d = driftHz + ddk * 0.3f;
      symbolPowers(bb, nbb, bt, bf, d, pw);
      float s = symbolSyncScore(pw);
      if(s > bestS) { bestS = s; bd = d; }
    }
    symbolPowers(bb, nbb, bt, bf, bd, pw);

    // Soft data bits: amplitude of the "1" tone minus the "0" tone
    float soft[162], rms = 0;
    for(int i = 0; i < 162; i++)
    {
      int s = SYNC[i];
      soft[i] = sqrtf(pw[i][s + 2]) - sqrtf(pw[i][s]);
      rms += soft[i] * soft[i];
    }
    rms = sqrtf(rms / 162) + 1e-20f;
    float amp = 0;
    for(int i = 0; i < 162; i++) { soft[i] /= rms; amp += fabsf(soft[i]); }
    amp /= 162;
    amp = fminf(fmaxf(amp, 0.3f), 0.95f);
    int mettab[2][256];
    buildMetricTable(mettab, amp);

    uint8_t symbols[162];
    for(int i = 0; i < 162; i++)
    {
      float v = 128.0f + 64.0f * soft[chanPos[i]];
      symbols[i] = (uint8_t)fminf(fmaxf(v, 0.0f), 255.0f);
    }

    uint8_t bits[81];
    if(fanoDecode(symbols, 81, bits, mettab, 25, 20000L * 81) <= 0) continue;

    // Verify against the received tones
    uint8_t channel[162];
    encodeSymbols(bits, channel);
    int agree = 0;
    for(int i = 0; i < 162; i++) agree += ((soft[i] > 0) == (channel[i] == 1));
    if(agree < 110) continue;

    char msg[32];
    if(!unpackMessage(bits, msg, sizeof(msg))) continue;

    bool dup = false;
    for(int k = 0; k < found; k++) if(!strcmp(spots[k].message, msg)) dup = true;
    if(dup) continue;

    // SNR from the decoded tones against the per-bin noise floor
    float sig = 0;
    for(int i = 0; i < 162; i++) sig += pw[i][SYNC[i] + 2 * channel[i]];
    sig /= 162;
    // pw is |sum|^2 over 256 samples; STFT bins used the same window length
    float snr = 10.0f * log10f(fmaxf(sig - noise, noise * 1e-4f) / noise) - 32.3f;

    WsprSpot &sp = spots[found++];
    sp.snr = snr;
    sp.dt = bt - FILTER_DELAY - 1.0f;
    sp.freq = CENTER_HZ + bf + 1.5f * TONE;
    sp.drift = (int)lrintf(bd);
    strncpy(sp.message, msg, sizeof(sp.message));
  }

  free(P);
  free(bb);
  return found;
}
