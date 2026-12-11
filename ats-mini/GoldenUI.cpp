#include <Arduino.h>
#include "GoldenUI.h"
#include "Common.h"
#include "Themes.h"
#include "Menu.h"
#include "Draw.h"
#include "Utils.h"
#include "Storage.h"
#include "Decoders.h"
#include "CallInfo.h"
#include "ScreenSpectrum.h"
#include "AudioCapture.h"
#include "LandMap.h"

#include <time.h>
#include <esp_system.h>

static constexpr uint16_t GC(uint8_t r, uint8_t g, uint8_t b)
{
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

// Palette sampled from the GOLDENRADIO screens
static constexpr uint16_t G_BG      = GC(  0,  42, 140);
static constexpr uint16_t G_BAR     = GC(  6,  30,  96);
static constexpr uint16_t G_TABLE   = GC(  6,  18,  52);
static constexpr uint16_t G_CHIP    = GC( 24,  96, 190);
static constexpr uint16_t G_EDGE    = GC(110, 230, 255);
static constexpr uint16_t G_WHITE   = GC(240, 250, 255);
static constexpr uint16_t G_YELLOW  = GC(255, 218,  60);
static constexpr uint16_t G_ORANGE  = GC(244, 142,  28);
static constexpr uint16_t G_GREEN   = GC( 70, 235,  70);
static constexpr uint16_t G_CYAN    = GC( 70, 225, 225);
static constexpr uint16_t G_DIM     = GC(130, 170, 205);
static constexpr uint16_t G_HDRROW  = GC( 70,  96, 120);
static constexpr uint16_t G_RED     = GC(255,  80,  70);
static constexpr uint16_t G_SMEMPTY = GC( 40,  70, 120);

static const char *modeName(int m);

static int wrapIdx(int v, int enc, int lo, int hi)
{
  int n = hi - lo + 1;
  return lo + (((v - lo + enc) % n) + n) % n;
}

//
// Shared pieces
//
static void text(const char *s, int x, int y, uint16_t color, const lgfx::IFont *font, uint8_t datum = TL_DATUM)
{
  spr.setFont(font);
  spr.setTextDatum(datum);
  spr.setTextColor(color);
  spr.drawString(s, x, y);
}

static void hintItem(int x, const char *icon, const char *label, uint16_t iconColor)
{
  // Small round "button" glyph followed by the action label
  int cy = 161;
  if(!strcmp(icon, "push"))
  {
    spr.drawCircle(x + 6, cy, 6, iconColor);
    spr.fillCircle(x + 6, cy, 3, iconColor);
  }
  else if(!strcmp(icon, "hold"))
  {
    spr.drawCircle(x + 6, cy, 6, iconColor);
    spr.fillCircle(x + 4, cy, 2, iconColor);
    spr.fillCircle(x + 8, cy, 2, iconColor);
  }
  else
  {
    // Rotate arrows
    spr.drawArc(x + 6, cy, 6, 4, 200, 340, iconColor);
    spr.drawArc(x + 6, cy, 6, 4, 20, 160, iconColor);
    spr.fillTriangle(x + 12, cy - 4, x + 12, cy + 1, x + 9, cy - 1, iconColor);
    spr.fillTriangle(x, cy + 4, x, cy - 1, x + 3, cy + 1, iconColor);
  }
  text(label, x + 15, cy - 4, G_WHITE, FONT_DEFAULT);
}

static void hintBar(const char *push, const char *rotate, const char *hold)
{
  spr.fillRect(0, 152, 320, 18, G_BAR);
  char vol[12];
  snprintf(vol, sizeof(vol), "VOL %u", volume);
  hintItem(4, "push", push, G_CYAN);
  hintItem(86, "rot", rotate, G_YELLOW);
  hintItem(170, "rot", vol, G_CYAN);
  hintItem(242, "hold", hold, G_CYAN);
}

static void utcText(char *buf, size_t len, bool seconds)
{
  if(!clockAvailable()) { snprintf(buf, len, seconds ? "--:--:--" : "--:--"); return; }
  time_t now = time(nullptr);
  struct tm tm;
  gmtime_r(&now, &tm);
  if(seconds) snprintf(buf, len, "%02d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
  else snprintf(buf, len, "%02d:%02d", tm.tm_hour, tm.tm_min);
}

static int batteryPercent()
{
  float v = batteryMonitor();
  if(v > 4.5f) return -1;                       // on USB power without a battery
  int pct = (int)((v - 3.3f) / (4.15f - 3.3f) * 100.0f);
  return constrain(pct, 0, 100);
}

static void freqText(char *buf, size_t len, char *unit)
{
  if(currentMode == FM)
  {
    snprintf(buf, len, "%lu.%02lu", (unsigned long)(currentFrequency / 1000000),
             (unsigned long)(currentFrequency % 1000000 / 10000));
    strcpy(unit, "MHz");
  }
  else if(currentMode == AM)
  {
    snprintf(buf, len, "%lu", (unsigned long)(currentFrequency / 1000));
    strcpy(unit, "kHz");
  }
  else
  {
    snprintf(buf, len, "%lu.%02lu", (unsigned long)(currentFrequency / 1000),
             (unsigned long)(currentFrequency % 1000 / 10));
    strcpy(unit, "kHz");
  }
}

//
// Main screen
//
static void drawHeader()
{
  // Wordmark
  spr.fillCircle(8, 8, 7, G_YELLOW);
  spr.fillCircle(8, 8, 4, G_BG);
  spr.fillRect(8, 6, 7, 3, G_BG);
  text("Golden", 19, 1, G_WHITE, &lgfx::fonts::FreeSansBold9pt7b);
  int w = spr.textWidth("Golden");
  text("Mini", 19 + w + 1, 1, G_YELLOW, &lgfx::fonts::FreeSansBold9pt7b);

  // Volume
  int x = 170;
  uint16_t vc = muteOn(MUTE_MAIN) ? G_RED : G_GREEN;
  spr.fillRect(x, 5, 3, 6, vc);
  spr.fillTriangle(x + 2, 8, x + 8, 2, x + 8, 14, vc);
  char buf[16];
  snprintf(buf, sizeof(buf), "%u", volume);
  text(buf, x + 11, 4, G_WHITE, FONT_DEFAULT);

  // Battery
  x = 202;
  int pct = batteryPercent();
  spr.drawRect(x, 3, 18, 10, G_WHITE);
  spr.fillRect(x + 18, 6, 2, 4, G_WHITE);
  if(pct >= 0)
  {
    uint16_t bc = pct < 20 ? G_RED : pct < 50 ? G_YELLOW : G_GREEN;
    spr.fillRect(x + 2, 5, 14 * pct / 100, 6, bc);
    snprintf(buf, sizeof(buf), "%d%%", pct);
    text(buf, x + 23, 4, pct < 20 ? G_RED : G_WHITE, FONT_DEFAULT);
  }
  else text("USB", x + 23, 4, G_WHITE, FONT_DEFAULT);

  // UTC clock
  utcText(buf, sizeof(buf), false);
  text("UTC", 263, 4, G_DIM, FONT_DEFAULT);
  text(buf, 318, 1, G_GREEN, FONT_SMALL, TR_DATUM);
}

static void drawSMeterGolden(int x, int y)
{
  // Scale 1 3 5 7 9 +20 above a segmented bar
  static const char *marks[] = { "1", "3", "5", "7", "9", "+20" };
  for(int i = 0; i < 6; i++)
    text(marks[i], x + 14 + i * 20, y, G_WHITE, FONT_DEFAULT, TC_DATUM);
  text("S", x, y + 11, G_WHITE, FONT_DEFAULT);
  int strength = getStrength(rssi);         // 1..17
  for(int i = 0; i < 15; i++)
  {
    uint16_t c = G_SMEMPTY;
    if(i < strength - 1) c = i < 9 ? G_GREEN : G_YELLOW;
    spr.fillRect(x + 9 + i * 8, y + 10, 7, 10, c);
  }
  // Pointer under the bar
  int px = x + 9 + constrain(strength - 1, 0, 15) * 8;
  spr.fillTriangle(px - 3, y + 26, px + 3, y + 26, px, y + 21, G_DIM);
}

static int chipX[6];

static void drawChips(int y)
{
  char band[16], mod[12], step[16], bw[12], agc[14];
  snprintf(band, sizeof(band), "BAND %s", getCurrentBand()->bandName);
  snprintf(mod, sizeof(mod), "MOD %s", bandModeDesc[currentMode]);
  snprintf(step, sizeof(step), "STEP %s", getCurrentStep()->desc);
  snprintf(bw, sizeof(bw), "BW %s", getCurrentBandwidth()->desc);
  if(!agcIdx && !agcNdx) snprintf(agc, sizeof(agc), "AGC AUTO");
  else snprintf(agc, sizeof(agc), "ATT %d", agcNdx);
  const char *chips[] = { band, mod, step, bw, agc, "SEEK" };
  const uint16_t cmds[] = { CMD_BAND, CMD_MODE, CMD_STEP, CMD_BANDWIDTH, CMD_AGC, CMD_SEEK };

  spr.setFont(FONT_DEFAULT);
  int widths[6], total = 0;
  for(int i = 0; i < 6; i++) { widths[i] = spr.textWidth(chips[i]) + 8; total += widths[i]; }
  // Spread spare space evenly
  int extra = (320 - total - 5) / 6;
  int x = 0;
  for(int i = 0; i < 6; i++)
  {
    int w = widths[i] + (extra > 0 ? extra : 0);
    if(i == 5) w = 320 - x;
    chipX[i] = x;
    bool active = currentCmd == cmds[i];
    spr.fillRect(x, y, w - 1, 15, active ? G_ORANGE : G_CHIP);
    spr.drawRect(x, y, w - 1, 15, active ? G_YELLOW : G_EDGE);
    text(chips[i], x + (w - 1) / 2, y + 4, active ? GC(20, 20, 20) : G_WHITE, FONT_DEFAULT, TC_DATUM);
    x += w;
  }
}

static void drawBandRange(int y)
{
  const Band *b = getCurrentBand();
  char lo[12], hi[12];
  if(currentMode == FM)
  {
    snprintf(lo, sizeof(lo), "%lu", (unsigned long)(b->minimumFreq / 1000000));
    snprintf(hi, sizeof(hi), "%lu", (unsigned long)(b->maximumFreq / 1000000));
  }
  else
  {
    snprintf(lo, sizeof(lo), "%lu", (unsigned long)(b->minimumFreq / 1000));
    snprintf(hi, sizeof(hi), "%lu", (unsigned long)(b->maximumFreq / 1000));
  }
  text(lo, 2, y, G_WHITE, FONT_DEFAULT);
  text(hi, 318, y, G_WHITE, FONT_DEFAULT, TR_DATUM);
  int x0 = 34, x1 = 286;
  spr.fillRect(x0, y + 3, x1 - x0, 3, GC(10, 140, 240));
  uint32_t span = b->maximumFreq > b->minimumFreq ? b->maximumFreq - b->minimumFreq : 1;
  int mx = x0 + (int)((uint64_t)(currentFrequency - b->minimumFreq) * (x1 - x0) / span);
  spr.fillRect(mx - 1, y, 4, 9, G_YELLOW);
}

static void drawLatestDecode(int y)
{
  DecodeRow r;
  char line[64];
  int dm = decoderMode();
  if(dm == DEC_OFF) return;
  if(decoderIsText(dm))
  {
    char t[48];
    size_t n = decoderText(t, sizeof(t));
    for(size_t i = 0; i < n; i++) if(t[i] == '\n') t[i] = ' ';
    snprintf(line, sizeof(line), "%s %s", modeName(dm), t);
  }
  else
  {
    if(decoderRows(&r, 1) < 1) return;
    snprintf(line, sizeof(line), "%s %+d %s", r.mode == DEC_WSPR ? "WSPR" : r.mode == DEC_FT4 ? "FT4" : "FT8", r.snr, r.msg);
  }
  spr.fillRect(0, y, 320, 11, G_TABLE);
  text(line, 3, y + 2, G_YELLOW, FONT_DEFAULT);
}

void drawLayoutGolden()
{
  spr.fillSprite(G_BG);
  drawHeader();

  // Frequency
  char f[16], unit[4];
  freqText(f, sizeof(f), unit);
  uint16_t fc = currentCmd == CMD_FREQ ? G_YELLOW : G_WHITE;
  text(f, 3, 18, fc, &lgfx::fonts::FreeSansBold18pt7b);
  int fw = spr.textWidth(f);
  text(unit, 3 + fw + 3, 32, G_WHITE, &lgfx::fonts::FreeSans9pt7b);
  if(currentCmd == CMD_FREQ)
    spr.fillRect(3, 46, fw, 2, G_YELLOW);

  drawSMeterGolden(186, 17);
  drawChips(51);
  drawBandRange(70);

  // Waterfall, or scan graphs while scanning
  if(currentCmd == CMD_SCAN)
    drawScanGraphs(currentFrequency);
  else
  {
    int maxHz = currentMode == FM ? 6000 : currentMode == AM ? 5000 : 3000;
    specDraw(0, 82, 320, 70, 18, maxHz);
    if(!specEnabled())
      text(audioStats().available ? "" : "No GPIO11 audio", 160, 112, G_DIM, FONT_DEFAULT, TC_DATUM);
  }

  // Station name / RDS over the spectrum
  const char *station = getStationName();
  if(station && *station && *station != (char)0xFF)
    text(station, 316, 84, G_YELLOW, FONT_SMALL, TR_DATUM);
  if(*getRadioText())
    text(getRadioText(), 160, 128, G_YELLOW, FONT_DEFAULT, TC_DATUM);

  drawLatestDecode(140);
  drawStatus(STATUS_OFFSET_X, 118);

  // ats-mini menus keep their sidebar, drawn over the left of the screen
  if(currentCmd != CMD_NONE && currentCmd != CMD_TUNE && currentCmd != CMD_FREQ &&
     currentCmd != CMD_SCAN)
  {
    // Lists for the chip being changed drop down right under that chip
    static const uint16_t chipCmds[] = { CMD_BAND, CMD_MODE, CMD_STEP, CMD_BANDWIDTH, CMD_AGC, CMD_SEEK };
    int x = 0, y = 40;
    for(int i = 0; i < 6; i++)
      if(currentCmd == chipCmds[i]) { x = chipX[i] < 320 - 88 ? chipX[i] : 320 - 88; y = 46; }
    drawSideBar(currentCmd, x, y);
  }

  // Knob/button hints
  if(currentCmd == CMD_NONE || currentCmd == CMD_TUNE)
    hintBar("MENU", getCurrentStep()->desc, "SLEEP");
  else if(currentCmd == CMD_FREQ)
    hintBar("NEXT", "DIGIT", "EXIT");
  else
    hintBar("OK", "SELECT", "EXIT");
}

//
// Decoder picker and decoder table
//
struct HamBand { const char *name; uint32_t lo, hi; uint32_t ft8, ft4, wspr; };
static const HamBand HAM[] =
{
  { "160",  1800000,  2000000,  1840000,  1840000,  1836600 },
  { "80",   3500000,  4000000,  3573000,  3575000,  3568600 },
  { "60",   5300000,  5410000,  5357000,  5357000,  5287200 },
  { "40",   7000000,  7300000,  7074000,  7047500,  7038600 },
  { "30",  10100000, 10150000, 10136000, 10140000, 10138700 },
  { "20",  14000000, 14350000, 14074000, 14080000, 14095600 },
  { "17",  18068000, 18168000, 18100000, 18104000, 18104600 },
  { "15",  21000000, 21450000, 21074000, 21140000, 21094600 },
  { "12",  24890000, 24990000, 24915000, 24919000, 24924600 },
  { "10",  28000000, 29700000, 28074000, 28180000, 28124600 },
};
static constexpr int HAM_COUNT = sizeof(HAM) / sizeof(HAM[0]);

enum Focus { F_LIST, F_BAND, F_MODE };
static Focus focus = F_LIST;
static int pickIdx = 0;          // picker tile, and pending mode in F_MODE
static int bandSel = 3;          // pending band in F_BAND
static int scroll = 0;

// Decoder modes selectable in the table's MODE focus
static const int MODE_MAP = -2;
static const int MODES[] = { DEC_FT8, DEC_FT4, DEC_WSPR, DEC_CW, DEC_RTTY, DEC_PSK31, DEC_NAVTEX, DEC_SSTV, MODE_MAP, DEC_OFF };
static const char *const MODE_NAMES[] = { "FT8", "FT4", "WSPR", "CW", "RTTY", "PSK31", "NAVTEX", "SSTV", "MAP", "OFF" };
static constexpr int MODE_COUNT = 10;
static int modeIndex(int m) { for(int i = 0; i < MODE_COUNT; i++) if(MODES[i] == m) return i; return 0; }
static const char *modeName(int m) { return MODE_NAMES[modeIndex(m)]; }
static const char *const decoderArg[] = { "off", "ft8", "ft4", "wspr", "cw", "rtty", "psk31", "navtex", "sstv" };

// Decoder grid (same order as GOLDENRADIO)
struct DecTile { const char *name; const char *desc; int mode; };
static const DecTile DEC_TILES[] =
{
  { "FT2",    "FT2 - very fast, 3.75 s (coming)",     -1 },
  { "FT4",    "FT4 - faster, 7.5 s",                  DEC_FT4 },
  { "FT8",    "FT8 - weak signals, 15 s",             DEC_FT8 },
  { "WSPR",   "WSPR - beacons, 2 minutes",            DEC_WSPR },
  { "PSK31",  "PSK31 - narrow-band text",             DEC_PSK31 },
  { "CW",     "CW - Morse, automatic speed",          DEC_CW },
  { "RTTY",   "RTTY - teletype, weather broadcasts",  DEC_RTTY },
  { "NAVTEX", "NAVTEX - notices to mariners, 518 kHz", DEC_NAVTEX },
  { "SSTV",   "SSTV - pictures, Martin and Scottie",  DEC_SSTV },
  { "WEFAX",  "WEFAX - weather charts (phone /rx)",   -1 },
};
static int decTile = 2;

// Settings grid
struct SetTile { const char *name; const char *desc; bool enabled; };
static const SetTile SET_TILES[] =
{
  { "DECODER", "DECODER - digital modes",        true },
  { "MAP",     "MAP - stations on a world map",  true },
  { "IMAGES",  "IMAGES - received SSTV pictures", true },
  { "MEM",     "MEM - memories",                 true },
  { "EIBI",    "EIBI - load broadcast schedule", true },
  { "WIFI",    "WIFI - network mode",            true },
  { "LIGHT",   "LIGHT - screen brightness",      true },
  { "LOC",     "LOC - my locator",               true },
  { "LANG",    "LANG - language (coming)",       false },
  { "MORE",    "MORE - all settings",            true },
};
static int setTile = 0;

// Frequency presets per mode: ham bands for FT8/FT4/WSPR/CW/PSK31,
// stations for RTTY weather and NAVTEX. Dial frequencies, USB.
struct Preset { const char *label; uint32_t hz; };
static const Preset CW_P[] = { {"160",1830000},{"80",3560000},{"60",5355000},{"40",7030000},{"30",10116000},
                               {"20",14060000},{"17",18086000},{"15",21060000},{"12",24906000},{"10",28060000} };
static const Preset PSK_P[] = { {"160",1838000},{"80",3580000},{"60",5366500},{"40",7040000},{"30",10142000},
                                {"20",14070000},{"17",18100000},{"15",21070000},{"12",24920000},{"10",28120000} };
static const Preset RTTY_P[] = { {"DWD 4",4581500},{"DWD 7",7644500},{"DWD 10",10099300},{"80",3590000},
                                 {"40",7040000},{"20",14080000},{"15",21080000},{"10",28080000} };
static const Preset NAV_P[] = { {"518",517000},{"490",489000},{"4209",4208500} };
static const Preset SSTV_P[] = { {"80",3845000},{"40",7171000},{"20",14230000},{"20b",14233000},
                                 {"15",21340000},{"10",28680000} };

static int presetCount(int mode)
{
  switch(mode)
  {
    case DEC_CW: return 10;
    case DEC_PSK31: return 10;
    case DEC_RTTY: return sizeof(RTTY_P) / sizeof(RTTY_P[0]);
    case DEC_NAVTEX: return sizeof(NAV_P) / sizeof(NAV_P[0]);
    case DEC_SSTV: return sizeof(SSTV_P) / sizeof(SSTV_P[0]);
    default: return HAM_COUNT;
  }
}

static Preset presetAt(int mode, int i)
{
  switch(mode)
  {
    case DEC_CW: return CW_P[i];
    case DEC_PSK31: return PSK_P[i];
    case DEC_RTTY: return RTTY_P[i];
    case DEC_NAVTEX: return NAV_P[i];
    case DEC_SSTV: return SSTV_P[i];
    default:
    {
      const HamBand &b = HAM[i];
      return { b.name, mode == DEC_FT4 ? b.ft4 : mode == DEC_WSPR ? b.wspr : b.ft8 };
    }
  }
}

// Preset matching the current frequency (same band for ham lists, within 3 kHz for stations)
static int currentPreset(int mode)
{
  if(mode == DEC_RTTY || mode == DEC_NAVTEX || mode == DEC_SSTV)
  {
    for(int i = 0; i < presetCount(mode); i++)
    {
      int32_t d = (int32_t)currentFrequency - (int32_t)presetAt(mode, i).hz;
      if(abs(d) <= 3000) return i;
    }
    if(mode == DEC_NAVTEX || mode == DEC_SSTV) return -1;
  }
  for(int i = 0; i < HAM_COUNT; i++)
    if(currentFrequency >= HAM[i].lo && currentFrequency <= HAM[i].hi)
    {
      if(mode == DEC_RTTY)
        for(int k = 0; k < presetCount(mode); k++)
          if(!strcmp(presetAt(mode, k).label, HAM[i].name)) return k;
      return mode == DEC_RTTY ? -1 : i;
    }
  return -1;
}

static void tuneUSB(uint32_t hz)
{
  if(!setVfoFrequency(vfoIdx, hz, USB))
  {
    setVfoFrequency(vfoIdx, hz, -1);
    setMode(USB);
  }
}

static void splash(const char *title)
{
  spr.fillSprite(TFT_BLACK);
  text(title, 160, 70, G_YELLOW, &lgfx::fonts::FreeSansBold12pt7b, MC_DATUM);
  text("please wait...", 160, 98, G_YELLOW, FONT_DEFAULT, MC_DATUM);
  spr.pushSprite(0, 0);
}

static void startDecoder(int mode, int preset)
{
  char title[24];
  snprintf(title, sizeof(title), "STARTING %s", modeName(mode));
  splash(title);
  if(preset < 0) preset = currentPreset(mode);
  if(preset >= 0) tuneUSB(presetAt(mode, preset).hz);
  else if(decoderIsText(mode) && mode != DEC_NAVTEX && currentMode != FM) setMode(USB);   // keep the dial
  else tuneUSB(presetAt(mode, mode == DEC_NAVTEX ? 0 : 3).hz);              // 518 kHz / 40 m
  decoderSetMode(decoderArg[mode]);
  scroll = 0;
  focus = F_LIST;
  currentCmd = CMD_DECODE;
}

void decoderScreenOpen()
{
  if(decoderMode() != DEC_OFF) { currentCmd = CMD_DECODE; focus = F_LIST; return; }
  currentCmd = CMD_DECPICK;
}

static void drawGlyph(int x, int y, const char *name, uint16_t c, uint16_t bg)
{
  // x,y is the top-left of a 32x26 icon area
  int cx = x + 16, cy = y + 13;
  if(!strcmp(name, "FT8") || !strcmp(name, "FT4") || !strcmp(name, "FT2"))
  {
    int bars = name[2] == '8' ? 7 : name[2] == '4' ? 4 : 2;
    for(int i = 0; i < bars; i++)
    {
      int h = 6 + ((i * 7 + bars) % 4) * 5;
      spr.fillRect(x + 3 + i * (26 / bars), y + 24 - h, 26 / bars - 2, h, c);
    }
  }
  else if(!strcmp(name, "WSPR"))
  {
    spr.fillTriangle(cx, y + 6, cx - 7, y + 25, cx + 7, y + 25, c);
    spr.drawArc(cx, y + 8, 12, 10, 210, 330, c);
  }
  else if(!strcmp(name, "CW")) { spr.fillRect(x + 3, cy - 2, 6, 4, c); spr.fillRect(x + 12, cy - 2, 16, 4, c); }
  else if(!strcmp(name, "RTTY") || !strcmp(name, "JTTY") || !strcmp(name, "NAVTEX") || !strcmp(name, "EIBI"))
  {
    for(int i = 0; i < 4; i++) spr.fillRect(x + 4, y + 4 + i * 6, 24 - (i % 2) * 8, 3, c);
  }
  else if(!strcmp(name, "SSTV") || !strcmp(name, "IMAGES"))
  {
    spr.drawRect(x + 3, y + 3, 26, 20, c);
    spr.fillTriangle(x + 5, y + 21, x + 13, y + 10, x + 20, y + 21, c);
    spr.fillCircle(x + 22, y + 9, 3, c);
  }
  else if(!strcmp(name, "WEFAX") || !strcmp(name, "MAP"))
  {
    spr.drawCircle(cx, cy, 11, c);
    spr.drawLine(cx - 11, cy, cx + 11, cy, c);
    spr.drawEllipse(cx, cy, 5, 11, c);
  }
  else if(!strcmp(name, "DECODER"))
  {
    for(int i = 0; i < 5; i++) spr.fillRect(x + 4 + i * 5, y + 22 - (i * 3 % 7) * 2 - 6, 3, (i * 3 % 7) * 2 + 6, c);
  }
  else if(!strcmp(name, "MEM")) { spr.fillRect(x + 7, y + 4, 18, 20, c); spr.fillRect(x + 11, y + 4, 10, 6, bg); }
  else if(!strcmp(name, "WIFI"))
  {
    for(int r = 4; r <= 12; r += 4) spr.drawArc(cx, y + 22, r, r - 2, 220, 320, c);
    spr.fillCircle(cx, y + 22, 2, c);
  }
  else if(!strcmp(name, "LIGHT"))
  {
    spr.fillCircle(cx, cy, 6, c);
    for(int a = 0; a < 8; a++)
    {
      float r = a * 0.785f;
      spr.drawLine(cx + cosf(r) * 9, cy + sinf(r) * 9, cx + cosf(r) * 12, cy + sinf(r) * 12, c);
    }
  }
  else if(!strcmp(name, "LOC"))
  {
    spr.fillCircle(cx, y + 10, 7, c);
    spr.fillTriangle(cx - 6, y + 13, cx + 6, y + 13, cx, y + 25, c);
    spr.fillCircle(cx, y + 10, 3, bg);
  }
  else if(!strcmp(name, "LANG")) text("Aa", cx, cy, c, &lgfx::fonts::FreeSansBold9pt7b, MC_DATUM);
  else { for(int i = -1; i <= 1; i++) spr.fillCircle(cx + i * 8, cy, 3, c); }
}

// 5x2 grid of icon tiles with a title line, like the GOLDENRADIO menus
static void drawTileGrid(const char *title, const char *const *names, const bool *enabled, int sel)
{
  spr.fillSprite(G_BG);
  text(title, 6, 3, G_YELLOW, FONT_SMALL);
  for(int i = 0; i < 10; i++)
  {
    int x = 4 + (i % 5) * 63, y = 22 + (i / 5) * 64;
    bool s = i == sel, en = enabled[i];
    uint16_t fill = s ? G_ORANGE : en ? GC(40, 170, 230) : GC(60, 100, 150);
    spr.fillRoundRect(x, y, 59, 60, 7, fill);
    spr.drawRoundRect(x, y, 59, 60, 7, s ? G_YELLOW : G_EDGE);
    uint16_t box = s ? GC(255, 196, 100) : en ? GC(95, 215, 250) : GC(90, 130, 175);
    spr.fillRoundRect(x + 10, y + 5, 39, 32, 5, box);
    drawGlyph(x + 13, y + 8, names[i], s ? GC(120, 50, 0) : en ? GC(0, 70, 140) : GC(50, 70, 100), box);
    text(names[i], x + 29, y + 46, s ? GC(30, 20, 0) : en ? G_WHITE : G_DIM, FONT_DEFAULT, TC_DATUM);
  }
}

static void drawPicker()
{
  const char *names[10]; bool en[10];
  for(int i = 0; i < 10; i++) { names[i] = DEC_TILES[i].name; en[i] = DEC_TILES[i].mode > 0; }
  drawTileGrid(DEC_TILES[decTile].desc, names, en, decTile);
  if(!clockAvailable() && DEC_TILES[decTile].mode > 0 && !decoderIsText(DEC_TILES[decTile].mode))
    text("Clock not set: connect Wi-Fi or open /rx", 160, 140, G_YELLOW, FONT_DEFAULT, TC_DATUM);
  hintBar(DEC_TILES[decTile].name, "SELECT", "BACK");
}

static void drawSettingsGrid()
{
  const char *names[10]; bool en[10];
  for(int i = 0; i < 10; i++) { names[i] = SET_TILES[i].name; en[i] = SET_TILES[i].enabled; }
  drawTileGrid(SET_TILES[setTile].desc, names, en, setTile);
  hintBar(SET_TILES[setTile].name, "SELECT", "BACK");
}

//
// Locator editor
//
static char locEdit[7];
static int locPos = 0;

static const char *locChars(int pos)
{
  if(pos < 2) return "ABCDEFGHIJKLMNOPQR";
  if(pos < 4) return "0123456789";
  return " ABCDEFGHIJKLMNOPQRSTUVWX";
}

static void locatorOpen()
{
  const char *cur = myLocator();
  strcpy(locEdit, *cur ? cur : "LM23  ");
  for(int i = strlen(locEdit); i < 6; i++) locEdit[i] = ' ';
  locEdit[6] = 0;
  locPos = 0;
  currentCmd = CMD_LOCEDIT;
}

static void drawLocator()
{
  spr.fillSprite(G_BG);
  text("LOC - my locator (Maidenhead)", 6, 3, G_YELLOW, FONT_SMALL);
  for(int i = 0; i < 6; i++)
  {
    int x = 22 + i * 47, y = 40;
    bool s = i == locPos;
    spr.fillRoundRect(x, y, 40, 48, 6, s ? G_ORANGE : G_CHIP);
    spr.drawRoundRect(x, y, 40, 48, 6, s ? G_YELLOW : G_EDGE);
    char ch[2] = { locEdit[i] == ' ' ? '-' : locEdit[i], 0 };
    text(ch, x + 20, y + 24, s ? GC(30, 20, 0) : G_WHITE, &lgfx::fonts::FreeSansBold18pt7b, MC_DATUM);
  }
  text("Used for km and beam heading in the decoder table.", 160, 102, G_DIM, FONT_DEFAULT, TC_DATUM);
  text("Last two characters are optional (leave as -).", 160, 114, G_DIM, FONT_DEFAULT, TC_DATUM);
  hintBar(locPos < 5 ? "NEXT" : "SAVE", "CHANGE", "CANCEL");
}

static uint16_t messageColor(const char *msg)
{
  if(!strncmp(msg, "CQ ", 3)) return G_CYAN;
  size_t n = strlen(msg);
  if((n >= 2 && !strcmp(msg + n - 2, "73")) || strstr(msg, "RR73")) return G_GREEN;
  return G_YELLOW;
}

static void drawDecoderTop(int mode, const char *status)
{
  spr.fillRect(0, 0, 320, 16, G_BAR);
  if(focus == F_MODE)
  {
    spr.fillRect(0, 0, 46, 15, G_ORANGE);
    text(MODE_NAMES[pickIdx], 23, 4, GC(30, 20, 0), FONT_DEFAULT, TC_DATUM);
  }
  else text(modeName(mode), 3, 1, G_YELLOW, FONT_SMALL);
  char f[16], unit[4], buf[48];
  freqText(f, sizeof(f), unit);
  snprintf(buf, sizeof(buf), "%s %s", f, bandModeDesc[currentMode]);
  int x = mode == DEC_NAVTEX || mode == DEC_PSK31 ? 54 : 44;
  text(buf, x, 1, G_WHITE, FONT_SMALL);
  text(status, 318 - 62, 4, G_YELLOW, FONT_DEFAULT, TR_DATUM);
  utcText(buf, sizeof(buf), true);
  text(buf, 318, 1, clockAvailable() ? G_GREEN : G_RED, FONT_SMALL, TR_DATUM);

  // Preset tiles (bands or stations)
  int n = presetCount(mode), cur = currentPreset(mode);
  int w = 320 / n;
  for(int i = 0; i < n; i++)
  {
    int tx = i * w, y = 18;
    bool isCur = i == cur, isSel = focus == F_BAND && i == bandSel;
    spr.fillRect(tx + 1, y, w - 2, 16, isCur ? G_ORANGE : G_CHIP);
    spr.drawRect(tx + 1, y, w - 2, 16, isSel ? G_YELLOW : G_EDGE);
    if(isSel) spr.drawRect(tx + 2, y + 1, w - 4, 14, G_YELLOW);
    text(presetAt(mode, i).label, tx + w / 2, y + 4, isCur ? GC(30, 20, 0) : G_WHITE, FONT_DEFAULT, TC_DATUM);
  }
}

// Text modes: header, presets, waterfall strip and the received text
static void drawTextView(int mode)
{
  spr.fillSprite(G_TABLE);
  char info[48];
  decoderTextInfo(info, sizeof(info));
  drawDecoderTop(mode, "");
  specDraw(0, 36, 320, 10, 0, mode == DEC_CW ? 1500 : 3000);
  spr.fillRect(0, 48, 320, 10, G_HDRROW);
  text(info[0] ? info : "Listening...", 4, 49, G_WHITE, FONT_DEFAULT);

  // Wrap the text ring into 52-column lines and show the last ones
  static char txt[2048];
  size_t n = decoderText(txt, sizeof(txt));
  static char lines[48][53];
  int count = 0, col = 0;
  lines[0][0] = 0;
  for(size_t i = 0; i < n; i++)
  {
    char c = txt[i];
    if(c == '\n' || col == 52)
    {
      count = (count + 1) % 48;
      col = 0;
      lines[count][0] = 0;
      if(c == '\n') continue;
    }
    lines[count][col++] = c;
    lines[count][col] = 0;
  }
  int total = n ? (int)(count + 1) : 0;   // lines held (ring may have wrapped)
  if(n >= sizeof(txt) - 1) total = 48;
  if(scroll > total - 9) scroll = total > 9 ? total - 9 : 0;
  for(int r = 0; r < 9; r++)
  {
    int idx = count - (8 - r) - scroll;
    if(idx < 0) { if(total < 48) continue; idx += 48; }
    text(lines[idx % 48], 4, 60 + r * 10, GC(101, 240, 170), FONT_DEFAULT);
  }
  if(!n)
    text(mode == DEC_NAVTEX ? "NAVTEX broadcasts are scheduled; messages start with ZCZC"
                            : "Tune to a signal; the decoder finds the tone itself", 160, 100, G_DIM, FONT_DEFAULT, TC_DATUM);

  switch(focus)
  {
    case F_LIST: hintBar("PRESET", "SCROLL", "MAIN"); break;
    case F_BAND: hintBar("MODE", "PRESET", "MAIN"); break;
    case F_MODE: hintBar("DONE", "MODE", "MAIN"); break;
  }
}

// Draw an SSTV picture scaled (nearest neighbour) into a box
static void drawPicture(const uint16_t *px, int lines, int x, int y, int w, int h)
{
  for(int dy = 0; dy < h; dy++)
  {
    int sy = dy * SSTV_H / h;
    const uint16_t *row = px + sy * SSTV_W;
    bool have = sy < lines;
    for(int dx = 0; dx < w; dx++)
      spr.drawPixel(x + dx, y + dy, have ? row[dx * SSTV_W / w] : GC(10, 14, 24));
  }
  spr.drawRect(x - 1, y - 1, w + 2, h + 2, G_EDGE);
}

static void drawSstvView()
{
  spr.fillSprite(G_TABLE);
  drawDecoderTop(DEC_SSTV, "");
  // Picture 145 x 116 on the left, status on the right
  const uint16_t *px;
  char info[48];
  int lines = 0;
  if(sstvImageGet(0, &px, info, sizeof(info), &lines))
    drawPicture(px, lines, 4, 37, 145, 116);
  else
  {
    spr.fillRect(4, 37, 145, 116, GC(10, 14, 24));
    spr.drawRect(3, 36, 147, 118, G_EDGE);
    text("No picture yet", 76, 90, G_DIM, FONT_DEFAULT, TC_DATUM);
  }
  char st[48];
  sstvStatus(st, sizeof(st));
  text(sstvReceiving() ? "RECEIVING" : "LISTENING", 158, 38, sstvReceiving() ? G_ORANGE : G_CYAN, FONT_SMALL);
  text(st, 158, 58, G_WHITE, FONT_DEFAULT);
  if(lines && !sstvReceiving()) { info[24] = 0; text(info, 158, 72, G_DIM, FONT_DEFAULT); }
  char buf[40];
  snprintf(buf, sizeof(buf), "%d picture%s saved", sstvImageCount(), sstvImageCount() == 1 ? "" : "s");
  text(buf, 158, 92, G_YELLOW, FONT_DEFAULT);
  text("Settings > IMAGES to view", 158, 104, G_DIM, FONT_DEFAULT);
  text("Martin M1/M2, Scottie S1/S2", 158, 124, G_DIM, FONT_DEFAULT);
  text("Starts on the VIS header", 158, 136, G_DIM, FONT_DEFAULT);
  switch(focus)
  {
    case F_LIST: hintBar("PRESET", "-", "MAIN"); break;
    case F_BAND: hintBar("MODE", "PRESET", "MAIN"); break;
    case F_MODE: hintBar("DONE", "MODE", "MAIN"); break;
  }
}

static int imageIdx = 0;

static void drawImages()
{
  spr.fillSprite(G_TABLE);
  int n = sstvImageCount();
  if(imageIdx >= n) imageIdx = n ? n - 1 : 0;
  const uint16_t *px;
  char info[48];
  int lines = 0;
  if(n && sstvImageGet(imageIdx, &px, info, sizeof(info), &lines))
  {
    drawPicture(px, lines, 1, 1, 190, 150);
    char buf[24];
    snprintf(buf, sizeof(buf), "%d / %d", imageIdx + 1, n);
    text(buf, 200, 4, G_YELLOW, FONT_SMALL);
    // info: "Mode  date time UTC  freq kHz" split over lines
    char *a = info, *b = strstr(info, "  ");
    if(b) { *b = 0; b += 2; }
    text(a, 200, 26, G_WHITE, FONT_SMALL);
    if(b)
    {
      char *c = strstr(b, "  ");
      if(c) { *c = 0; c += 2; }
      text(b, 200, 48, G_WHITE, FONT_DEFAULT);
      if(c) text(c, 200, 60, G_WHITE, FONT_DEFAULT);
    }
    snprintf(buf, sizeof(buf), "%d/256 lines", lines);
    text(buf, 200, 76, G_DIM, FONT_DEFAULT);
    text("Download in /rx", 200, 120, G_DIM, FONT_DEFAULT);
    text("(kept until restart)", 200, 132, G_DIM, FONT_DEFAULT);
  }
  else
  {
    text("IMAGES", 6, 3, G_YELLOW, FONT_SMALL);
    text("No SSTV pictures yet.", 160, 60, G_WHITE, FONT_SMALL, TC_DATUM);
    text("Decoder > SSTV, then tune to 14230 kHz USB", 160, 86, G_DIM, FONT_DEFAULT, TC_DATUM);
  }
  hintBar("NEXT", "PICTURE", "BACK");
}

static void drawTable()
{
  int mode = decoderMode();
  if(mode == DEC_SSTV) { drawSstvView(); return; }
  if(decoderIsText(mode)) { drawTextView(mode); return; }
  spr.fillSprite(G_TABLE);

  int last = decoderLastCount();
  char status[16];
  if(decoderBusy()) snprintf(status, sizeof(status), "DECODING");
  else if(last >= 0) snprintf(status, sizeof(status), "+%d MSG", last);
  else status[0] = 0;
  drawDecoderTop(mode, status);
  // Slot progress
  spr.fillRect(0, 15, 320 * decoderProgress() / 100, 2, G_ORANGE);

  // Thin waterfall strip of the audio passband
  specDraw(0, 36, 320, 10, 0, 3000);

  // Column headings
  spr.fillRect(0, 48, 320, 10, G_HDRROW);
  text("dB", 14, 49, G_WHITE, FONT_DEFAULT, TR_DATUM);
  text("Hz", 44, 49, G_YELLOW, FONT_DEFAULT, TR_DATUM);
  text("MESSAGES", 50, 49, G_WHITE, FONT_DEFAULT);
  text("COUNTRY", 186, 49, G_CYAN, FONT_DEFAULT);
  if(*myLocator())
  {
    text("km", 282, 49, G_WHITE, FONT_DEFAULT, TR_DATUM);
    text("AZ", 316, 49, G_YELLOW, FONT_DEFAULT, TR_DATUM);
  }
  else text("set LOC", 316, 49, G_YELLOW, FONT_DEFAULT, TR_DATUM);

  static DecodeRow rows[48];
  int n = decoderRows(rows, 48);
  if(scroll > n - 1) scroll = n > 0 ? n - 1 : 0;

  // Remember grids seen in this list so later messages can show distance too
  struct { char call[13]; char grid[7]; } seen[48];
  int nseen = 0;
  for(int i = n - 1; i >= 0; i--)
  {
    char call[13], grid[7];
    messageStation(rows[i].msg, call, grid);
    if(call[0] && grid[0] && nseen < 48)
    {
      strcpy(seen[nseen].call, call);
      strcpy(seen[nseen].grid, grid);
      nseen++;
    }
  }

  const char *me = myLocator();
  for(int r = 0; r < 8 && scroll + r < n; r++)
  {
    const DecodeRow &d = rows[scroll + r];
    int y = 60 + r * 11;
    char tmp[40];
    snprintf(tmp, sizeof(tmp), "%d", d.snr);
    text(tmp, 14, y, G_WHITE, FONT_DEFAULT, TR_DATUM);
    snprintf(tmp, sizeof(tmp), "%u", d.df);
    text(tmp, 44, y, G_YELLOW, FONT_DEFAULT, TR_DATUM);
    snprintf(tmp, sizeof(tmp), "%.22s", d.msg);
    text(tmp, 50, y, messageColor(d.msg), FONT_DEFAULT);

    char call[13], grid[7];
    messageStation(d.msg, call, grid);
    if(call[0] && !grid[0])
      for(int k = 0; k < nseen; k++) if(!strcmp(seen[k].call, call)) { strcpy(grid, seen[k].grid); break; }
    const char *country = call[0] ? callCountry(call) : "";
    text(country, 186, y, G_WHITE, FONT_DEFAULT);
    int km, az;
    if(*me && grid[0] && gridDistance(me, grid, &km, &az))
    {
      snprintf(tmp, sizeof(tmp), "%d", km);
      text(tmp, 282, y, G_WHITE, FONT_DEFAULT, TR_DATUM);
      snprintf(tmp, sizeof(tmp), "%d", az);
      text(tmp, 312, y, G_YELLOW, FONT_DEFAULT, TR_DATUM);
      spr.drawCircle(315, y + 1, 1, G_YELLOW);
    }
  }
  if(!n)
  {
    const char *msg = !clockAvailable() ? "Clock not set: connect Wi-Fi or open /rx on your phone"
                    : !audioStats().available ? "GPIO11 audio input not available"
                    : "Listening... decodes appear at the end of each slot";
    text(msg, 160, 96, G_DIM, FONT_DEFAULT, TC_DATUM);
  }

  // Scroll bar
  if(n > 8)
  {
    int h = 88 * 8 / n, y = 60 + (88 - h) * scroll / (n - 8 > 0 ? n - 8 : 1);
    spr.fillRect(318, y, 2, h, G_DIM);
  }

  switch(focus)
  {
    case F_LIST: hintBar("BAND", "SCROLL", "MAIN"); break;
    case F_BAND: hintBar("MODE", "BAND", "MAIN"); break;
    case F_MODE: hintBar("DONE", "MODE", "MAIN"); break;
  }
}

//
// MAP: decoded stations on a world map around the operator
//
static int mapZoomIdx = 2;                 // 1x, 2x, 3x, 5x
static const int MAP_ZOOMS[] = { 1, 2, 3, 5 };
static int mapPeriodIdx = 1;               // 15 min, 1 h, all
static const uint32_t MAP_PERIODS[] = { 15 * 60, 60 * 60, 0 };
static const char *const MAP_PERIOD_NAMES[] = { "15 MIN", "1 HOUR", "ALL" };

static void drawMap()
{
  const int MY = 16, MH = 136;             // map area below the header
  int z = MAP_ZOOMS[mapZoomIdx];
  float spanLon = 360.0f / z, spanLat = spanLon * MH / 320.0f;
  float myLat = 0, myLon = 0;
  bool haveMe = gridToLatLon(myLocator(), &myLat, &myLon);
  float cLat = haveMe && z > 1 ? myLat : 0, cLon = haveMe && z > 1 ? myLon : 0;
  if(spanLat < 180) cLat = constrain(cLat, -90 + spanLat / 2, 90 - spanLat / 2);
  float lon0 = cLon - spanLon / 2, lat0 = cLat + spanLat / 2;

  // Land and sea
  const uint16_t sea = GC(4, 26, 72), land = GC(30, 104, 64), coast = GC(70, 160, 100);
  for(int py = 0; py < MH; py++)
  {
    float lat = lat0 - (py + 0.5f) * spanLat / MH;
    bool prev = false;
    for(int px = 0; px < 320; px++)
    {
      float lon = lon0 + (px + 0.5f) * spanLon / 320;
      bool l = landAt(lat, lon);
      spr.drawPixel(px, MY + py, l ? (l != prev && px ? coast : land) : sea);
      prev = l;
    }
  }
  // Graticule
  int step = z >= 3 ? 10 : 30;
  for(int lo = (int)ceilf(lon0 / step) * step; lo < lon0 + spanLon; lo += step)
    spr.drawFastVLine((int)((lo - lon0) / spanLon * 320), MY, MH, GC(40, 70, 120));
  for(int la = (int)ceilf((lat0 - spanLat) / step) * step; la < lat0; la += step)
    spr.drawFastHLine(0, MY + (int)((lat0 - la) / spanLat * MH), 320, GC(40, 70, 120));

  auto project = [&](float lat, float lon, int *x, int *y) -> bool {
    float dl = fmodf(lon - lon0 + 720.0f, 360.0f);
    *x = (int)(dl / spanLon * 320);
    *y = MY + (int)((lat0 - lat) / spanLat * MH);
    return *x >= 0 && *x < 320 && *y >= MY && *y < MY + MH;
  };

  // Stations from the decode log, newest first, one dot per callsign
  uint32_t now = time(nullptr);
  uint32_t period = MAP_PERIODS[mapPeriodIdx];
  size_t n = decoderLogCount();
  uint32_t newest = 0;
  static char seenCalls[150][13];
  int nseen = 0, plotted = 0;
  int mx = 0, my = 0;
  bool meVisible = haveMe && project(myLat, myLon, &mx, &my);
  for(size_t i = n; i-- > 0 && nseen < 150;)
  {
    LogEntry e;
    if(!decoderLogGet(i, e)) break;
    if(!newest) newest = e.epoch;
    if(period && clockAvailable() && now - e.epoch > period) break;
    char call[13], grid[7];
    messageStation(e.msg, call, grid);
    if(!call[0] || !grid[0]) continue;
    bool dup = false;
    for(int k = 0; k < nseen && !dup; k++) dup = !strcmp(seenCalls[k], call);
    if(dup) continue;
    strcpy(seenCalls[nseen++], call);
    float lat, lon;
    int x, y;
    if(!gridToLatLon(grid, &lat, &lon) || !project(lat, lon, &x, &y)) continue;
    bool fresh = e.epoch == newest;
    if(fresh && meVisible) spr.drawLine(mx, my, x, y, GC(255, 220, 120));
    uint16_t col = e.mode == DEC_WSPR ? GC(255, 150, 210) : fresh ? G_YELLOW : G_GREEN;
    spr.fillCircle(x, y, fresh ? 3 : 2, col);
    if(z >= 3) text(call, x + 4, y - 9, G_WHITE, FONT_DEFAULT);
    plotted++;
  }
  if(meVisible)
  {
    spr.fillCircle(mx, my, 4, G_RED);
    spr.drawCircle(mx, my, 5, G_WHITE);
  }

  // Header
  spr.fillRect(0, 0, 320, 16, G_BAR);
  char buf[48];
  snprintf(buf, sizeof(buf), "%dx MAP", z);
  text(buf, 3, 1, G_YELLOW, FONT_SMALL);
  snprintf(buf, sizeof(buf), "%d stations  %s", plotted, MAP_PERIOD_NAMES[mapPeriodIdx]);
  text(buf, 72, 4, G_WHITE, FONT_DEFAULT);
  if(!haveMe) text("set LOC", 238, 4, G_YELLOW, FONT_DEFAULT, TR_DATUM);
  utcText(buf, sizeof(buf), true);
  text(buf, 318, 1, clockAvailable() ? G_GREEN : G_RED, FONT_SMALL, TR_DATUM);
  hintBar("PERIOD", "ZOOM", "BACK");
}

void drawDecoderScreen()
{
  switch(currentCmd)
  {
    case CMD_DECPICK: drawPicker(); break;
    case CMD_GSET:    drawSettingsGrid(); break;
    case CMD_LOCEDIT: drawLocator(); break;
    case CMD_MAP:     drawMap(); break;
    case CMD_IMAGES:  drawImages(); break;
    default:          drawTable(); break;
  }
}

void goldenSettingsOpen()
{
  currentCmd = CMD_GSET;
}

bool decoderScreenRotate(uint16_t cmd, int16_t enc)
{
  if(cmd == CMD_DECPICK) { decTile = wrapIdx(decTile, enc, 0, 9); return true; }
  if(cmd == CMD_GSET)    { setTile = wrapIdx(setTile, enc, 0, 9); return true; }
  if(cmd == CMD_MAP)     { mapZoomIdx = constrain(mapZoomIdx + enc, 0, 3); return true; }
  if(cmd == CMD_IMAGES)  { int n = sstvImageCount(); if(n) imageIdx = wrapIdx(imageIdx, enc, 0, n - 1); return true; }
  if(cmd == CMD_LOCEDIT)
  {
    const char *set = locChars(locPos);
    const char *p = strchr(set, locEdit[locPos]);
    int idx = p ? p - set : 0;
    locEdit[locPos] = set[wrapIdx(idx, enc, 0, strlen(set) - 1)];
    return true;
  }
  switch(focus)
  {
    case F_LIST:
      // Text view scrolls back in time; the table scrolls down the list
      scroll = constrain(scroll + (decoderIsText(decoderMode()) ? -enc : enc), 0, 47);
      break;
    case F_BAND:
      bandSel = wrapIdx(bandSel, enc, 0, presetCount(decoderMode()) - 1);
      break;
    case F_MODE:
      pickIdx = wrapIdx(pickIdx, enc, 0, MODE_COUNT - 1);
      break;
  }
  return true;
}

bool decoderScreenClick(uint16_t cmd, bool shortPress)
{
  // A longer press leaves to the main screen; the decoder keeps running
  if(shortPress)
  {
    currentCmd = CMD_NONE;
    return true;
  }
  if(cmd == CMD_DECPICK)
  {
    int m = DEC_TILES[decTile].mode;
    if(m > 0) startDecoder(m, -1);
    else statusShow(DEC_TILES[decTile].name, "Not available yet");
    return true;
  }
  if(cmd == CMD_GSET)
  {
    switch(setTile)
    {
      case 0: decoderScreenOpen(); break;
      case 3: menuIdx = 7; currentCmd = CMD_MENU; clickHandler(CMD_MENU, false); break;   // Memory
      case 4: settingsIdx = 18; currentCmd = CMD_SETTINGS; clickHandler(CMD_SETTINGS, false); break; // Load EiBi
      case 5: settingsIdx = 23; currentCmd = CMD_SETTINGS; clickHandler(CMD_SETTINGS, false); break; // Wi-Fi
      case 6: currentCmd = CMD_BRT; break;
      case 1: currentCmd = CMD_MAP; break;
      case 2: imageIdx = 0; currentCmd = CMD_IMAGES; break;
      case 7: locatorOpen(); break;
      case 9: settingsIdx = 0; currentCmd = CMD_SETTINGS; break;
      default: statusShow(SET_TILES[setTile].name, "Coming in a later update"); break;
    }
    return true;
  }
  if(cmd == CMD_MAP)
  {
    mapPeriodIdx = (mapPeriodIdx + 1) % 3;
    return true;
  }
  if(cmd == CMD_IMAGES)
  {
    int n = sstvImageCount();
    if(n) imageIdx = (imageIdx + 1) % n;
    return true;
  }
  if(cmd == CMD_LOCEDIT)
  {
    if(locPos < 5) { locPos++; return true; }
    char g6[7];
    strcpy(g6, locEdit);
    for(int i = 5; i >= 0 && g6[i] == ' '; i--) g6[i] = 0;
    if(strlen(g6) == 5) g6[4] = 0;   // a single subsquare letter is not valid
    setMyLocator(g6);
    statusShow("Locator saved", g6);
    currentCmd = CMD_NONE;
    return true;
  }
  switch(focus)
  {
    case F_LIST:
      bandSel = currentPreset(decoderMode());
      if(bandSel < 0) bandSel = 0;
      focus = F_BAND;
      break;
    case F_BAND:
      if(bandSel != currentPreset(decoderMode())) startDecoder(decoderMode(), bandSel);
      pickIdx = modeIndex(decoderMode());
      focus = F_MODE;
      break;
    case F_MODE:
      if(MODES[pickIdx] == MODE_MAP) { currentCmd = CMD_MAP; focus = F_LIST; return true; }
      if(MODES[pickIdx] == DEC_OFF) { decoderSetMode("off"); currentCmd = CMD_NONE; }
      else if(MODES[pickIdx] != decoderMode()) startDecoder(MODES[pickIdx], -1);
      focus = F_LIST;
      break;
  }
  return true;
}

// Show once after boot why the radio restarted, if it was not a normal power-on
static void reportResetReason()
{
  const char *why = nullptr;
  switch(esp_reset_reason())
  {
    case ESP_RST_TASK_WDT: why = "Task watchdog"; break;
    case ESP_RST_INT_WDT:  why = "Interrupt watchdog"; break;
    case ESP_RST_WDT:      why = "Watchdog"; break;
    case ESP_RST_PANIC:    why = "Crash (panic)"; break;
    case ESP_RST_BROWNOUT: why = "Power dip (brownout)"; break;
    default: break;
  }
  if(why) statusShow("Last restart:", why, 8000);
}

bool goldenTick()
{
  static bool reported = false;
  if(!reported && millis() > 4000) { reported = true; reportResetReason(); }

  // Safety net: if the UI loop stalls while the waterfall runs, turn the
  // waterfall off so the knob and button always keep working.
  static uint32_t lastCall = 0, slowCount = 0;
  static bool waterfallBlocked = false;
  uint32_t now = millis();
  if(specEnabled() && lastCall && now - lastCall > 250) slowCount++;
  else if(lastCall && now - lastCall < 100 && slowCount) slowCount--;
  lastCall = now;
  if(slowCount >= 8 && !waterfallBlocked)
  {
    waterfallBlocked = true;
    statusShow("Waterfall off", "Radio was too busy");
  }

  bool want = !sleepOn() && !waterfallBlocked && currentCmd != CMD_SCAN &&
              (uiLayoutIdx == UI_GOLDEN || currentCmd == CMD_DECODE);
  specEnable(want);
  bool redraw = specTick() && currentCmd != CMD_DECPICK && currentCmd != CMD_GSET &&
                currentCmd != CMD_LOCEDIT && currentCmd != CMD_MAP;

  // Decoder table: refresh on new results and once a second for clock/progress
  if(currentCmd == CMD_DECODE || currentCmd == CMD_MAP)
  {
    static uint32_t lastSeq = 0, lastMs = 0;
    uint32_t s = decoderSeq();
    uint32_t every = currentCmd == CMD_MAP ? 5000 : 1000;
    if(s != lastSeq || millis() - lastMs > every) { lastSeq = s; lastMs = millis(); redraw = true; }
  }
  else if(uiLayoutIdx == UI_GOLDEN && decoderMode() != DEC_OFF)
  {
    static uint32_t lastSeq = 0;
    if(decoderSeq() != lastSeq) { lastSeq = decoderSeq(); redraw = true; }
  }
  return redraw;
}
