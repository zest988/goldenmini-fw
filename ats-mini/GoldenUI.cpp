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
#include "Flags.h"
#include "RfScope.h"
#include "RxWeb.h"

#include <time.h>
#include <esp_system.h>
#include <WiFi.h>
#include <esp_mac.h>
#include <esp_heap_caps.h>
#include <Preferences.h>

static constexpr uint16_t GC(uint8_t r, uint8_t g, uint8_t b)
{
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

// Palette sampled from the GOLDENRADIO screens
static constexpr uint16_t G_BG      = GC( 10,  40, 110);   // dark navy: the whole screen
static constexpr uint16_t G_BAR     = GC( 10,  40, 110);
static constexpr uint16_t G_TABLE   = GC(  5,  16,  54);   // decode tables sit a shade darker
static constexpr uint16_t G_CHIP    = GC( 60, 140, 215);   // chips are filled, brighter than the screen
static constexpr uint16_t G_CHIP2   = GC( 60, 140, 215);
static constexpr uint16_t G_EDGE    = GC(110, 230, 255);
static constexpr uint16_t G_WHITE   = GC(240, 250, 255);
static constexpr uint16_t G_YELLOW  = GC(255, 218,  60);
static constexpr uint16_t G_GOLD    = GC(230, 205,  40);   // the selected chip, tile or list row
static constexpr uint16_t G_GREEN   = GC( 70, 235,  70);
static constexpr uint16_t G_CYAN    = GC( 70, 225, 225);
static constexpr uint16_t G_DIM     = GC(130, 170, 205);
static constexpr uint16_t G_HDRROW  = GC( 70,  96, 120);
static constexpr uint16_t G_RED     = GC(255,  80,  70);
static constexpr uint16_t G_SMEMPTY = GC(100, 115, 150);   // unlit S-meter segments
static constexpr uint16_t G_CHIPTXT = GC(240, 250, 255);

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
  else if(!strcmp(icon, "dbl"))
  {
    spr.drawCircle(x + 6, cy, 6, iconColor);
    spr.fillCircle(x + 3, cy, 2, iconColor);
    spr.fillCircle(x + 9, cy, 2, iconColor);
  }
  else if(!strcmp(icon, "hold"))
  {
    spr.drawCircle(x + 6, cy, 6, iconColor);
    spr.drawCircle(x + 6, cy, 3, iconColor);
    spr.fillCircle(x + 6, cy, 1, iconColor);
  }
  else
  {
    // Rotate arrows
    spr.drawArc(x + 6, cy, 6, 4, 200, 340, iconColor);
    spr.drawArc(x + 6, cy, 6, 4, 20, 160, iconColor);
    spr.fillTriangle(x + 12, cy - 4, x + 12, cy + 1, x + 9, cy - 1, iconColor);
    spr.fillTriangle(x, cy + 4, x, cy - 1, x + 3, cy + 1, iconColor);
  }
  if(label && *label) text(label, x + 15, cy - 4, G_WHITE, FONT_DEFAULT);
}

// Bottom bar: push | rotate | volume | double press | long press, like GOLDENRADIO
static void hintBar(const char *push, const char *rotate, const char *hold, const char *dbl = nullptr)
{
  spr.fillRect(0, 152, 320, 18, G_BG);
  spr.drawFastHLine(0, 152, 320, G_EDGE);
  char vol[12];
  snprintf(vol, sizeof(vol), "VOL %u", volume);
  hintItem(3, "push", push, G_CYAN);
  hintItem(80, "rot", rotate, G_CYAN);
  hintItem(150, "rot", vol, G_CYAN);
  hintItem(212, "dbl", dbl, G_CYAN);
  spr.setFont(FONT_DEFAULT);
  int hw = spr.textWidth(hold);
  hintItem(316 - 15 - hw, "hold", hold, G_CYAN);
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

// Audio spectrum drawn as blocks, the way GOLDENRADIO shows it on the main screen
static void drawSpectrumBars(int x, int y, int w, int h, int maxHz)
{
  const int BARS = 40, SEG = 4, LOHZ = 150;
  int seats = h / SEG;
  for(int b = 0; b < BARS; b++)
  {
    int lo = LOHZ + (maxHz - LOHZ) * b / BARS;
    int hi = LOHZ + (maxHz - LOHZ) * (b + 1) / BARS;
    int lit = (int)(specLevel(lo, hi) * seats + 0.5f);
    int bx = x + b * w / BARS, bw = w / BARS - 2;
    for(int s = 0; s < lit && s < seats; s++)
      spr.fillRect(bx, y + h - (s + 1) * SEG, bw, SEG - 1,
                   GC(30, 200 + 55 * s / seats, 60 + 190 * s / seats));
  }
}

static void drawSMeterGolden(int x, int y)
{
  int strength = getStrength(rssi);         // 1..17
  if(currentMode == FM)
  {
    // Staircase of bars, as GOLDENRADIO shows on FM
    int lit = (strength * 8 + 8) / 17;
    for(int i = 0; i < 8; i++)
    {
      int h = 5 + i * 3;
      spr.fillRect(226 + i * 10, y + 29 - h, 8, h, i < lit ? G_GOLD : GC(40, 150, 220));
    }
    return;
  }
  // Scale 1 3 5 7 9 +20 over a segmented bar
  static const char *marks[] = { "1", "3", "5", "7", "9", "+20" };
  for(int i = 0; i < 6; i++)
    text(marks[i], x + 16 + i * 21, y, G_WHITE, FONT_DEFAULT, TC_DATUM);
  text("S", x, y + 11, G_WHITE, FONT_DEFAULT);
  for(int i = 0; i < 16; i++)
    spr.fillRect(x + 10 + i * 7, y + 11, 6, 10, i < strength - 1 ? G_GREEN : G_SMEMPTY);
  // Pointer under the bar
  int px = x + 10 + constrain(strength - 1, 0, 15) * 7 + 3;
  spr.fillTriangle(px - 4, y + 27, px + 4, y + 27, px, y + 22, G_DIM);
}

static int chipX[6];

// Name of the setting a drop-down is changing, for the button bar
static const char *chipName(uint16_t cmd)
{
  switch(cmd)
  {
    case CMD_BAND: return "BAND";
    case CMD_MODE: return "MOD";
    case CMD_STEP: return "STEP";
    case CMD_BANDWIDTH: return "BW";
    case CMD_AGC: return "AGC";
    case CMD_SEEK: return "SEEK";
    case CMD_VOLUME: return "VOL";
    case CMD_BRT: return "LIGHT";
    case CMD_MEMORY: return "MEM";
    default: return "OK";
  }
}

static void drawChips(int y)
{
  char band[16], mod[12], step[16], bw[12], agc[14];
  snprintf(band, sizeof(band), "BAND %s", getCurrentBand()->bandName);
  snprintf(mod, sizeof(mod), "MOD %s", bandModeDesc[currentMode]);
  snprintf(step, sizeof(step), "%s %s", strlen(getCurrentStep()->desc) > 4 ? "ST" : "STEP", getCurrentStep()->desc);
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
    spr.fillRect(x, y, w - 1, 15, active ? G_GOLD : G_CHIP);
    spr.drawRect(x, y, w - 1, 15, active ? G_GOLD : G_EDGE);
    text(chips[i], x + (w - 1) / 2, y + 4, active ? GC(25, 20, 0) : G_CHIPTXT, FONT_DEFAULT, TC_DATUM);
    if(i == 5)
    {
      uint16_t ac = active ? GC(20, 20, 20) : G_WHITE;
      spr.fillTriangle(x + 3, y + 7, x + 7, y + 3, x + 7, y + 11, ac);
      spr.fillTriangle(x + w - 5, y + 7, x + w - 9, y + 3, x + w - 9, y + 11, ac);
    }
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
  uint32_t from, to;
  rfScopeSpan(&from, &to);
  if(from && rfScopeActive() && decoderMode() == DEC_OFF)
  {
    // Edges of the RF waterfall below
    if(currentMode == FM)
    {
      snprintf(lo, sizeof(lo), "%lu.%lu", (unsigned long)(from / 1000000), (unsigned long)(from % 1000000 / 100000));
      snprintf(hi, sizeof(hi), "%lu.%lu", (unsigned long)(to / 1000000), (unsigned long)(to % 1000000 / 100000));
    }
    else
    {
      snprintf(lo, sizeof(lo), "%lu", (unsigned long)(from / 1000));
      snprintf(hi, sizeof(hi), "%lu", (unsigned long)(to / 1000));
    }
    text(lo, 2, y, G_CYAN, FONT_DEFAULT);
    text(hi, 318, y, G_CYAN, FONT_DEFAULT, TR_DATUM);
    text("RF", 160, y, G_DIM, FONT_DEFAULT, TC_DATUM);
    return;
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
  if(decoderShowsText(dm))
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
    uint32_t from, to;
    rfScopeSpan(&from, &to);
    if(rfScopeActive() && decoderMode() == DEC_OFF)
    {
      rfScopeDraw(0, 82, 320, 70);
      if(!from) text("RF waterfall: first sweep after tuning stops", 160, 112, G_DIM, FONT_DEFAULT, TC_DATUM);
    }
    else
    {
      int maxHz = currentMode == FM ? 6000 : currentMode == AM ? 5000 : 3000;
      drawSpectrumBars(0, 82, 320, 70, maxHz);
      if(!specEnabled())
        text(audioStats().available ? "" : "No GPIO11 audio", 160, 112, G_DIM, FONT_DEFAULT, TC_DATUM);
    }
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
    hintBar("COMMAND", getCurrentStep()->desc, "SET", "MEM");
  else if(currentCmd == CMD_FREQ)
    hintBar("FREQ", "SELECT", "EXIT");
  else
    hintBar(chipName(currentCmd), "SELECT", "EXIT");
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
static const int MODES[] = { DEC_FT8, DEC_FT4, DEC_WSPR, DEC_JS8, DEC_CW, DEC_RTTY, DEC_PSK31, DEC_NAVTEX, DEC_SSTV, DEC_WEFAX, MODE_MAP, DEC_OFF };
static const char *const MODE_NAMES[] = { "FT8", "FT4", "WSPR", "JS8", "CW", "RTTY", "PSK31", "NAVTEX", "SSTV", "WEFAX", "MAP", "OFF" };
static constexpr int MODE_COUNT = 12;
static int modeIndex(int m) { for(int i = 0; i < MODE_COUNT; i++) if(MODES[i] == m) return i; return 0; }
static const char *modeName(int m) { return MODE_NAMES[modeIndex(m)]; }
static const char *const decoderArg[] = { "off", "ft8", "ft4", "wspr", "cw", "rtty", "psk31", "navtex", "sstv", "wefax", "js8" };

// Decoder grid (same order as GOLDENRADIO)
struct DecTile { const char *name; const char *desc; int mode; };
static const DecTile DEC_TILES[] =
{
  { "PSK31",  "PSK31 - narrow-band text",             DEC_PSK31 },
  { "FT4",    "FT4 - faster, 7.5 s",                  DEC_FT4 },
  { "FT8",    "FT8 - weak signals, 15 s",             DEC_FT8 },
  { "WSPR",   "WSPR - beacons, 2 minutes",            DEC_WSPR },
  { "JS8",    "JS8 - JS8Call keyboard chat, 15 s",    DEC_JS8 },
  { "CW",     "CW - Morse, automatic speed",          DEC_CW },
  { "RTTY",   "RTTY - teletype, weather broadcasts",  DEC_RTTY },
  { "NAVTEX", "NAVTEX - notices to mariners, 518 kHz", DEC_NAVTEX },
  { "SSTV",   "SSTV - pictures, Martin and Scottie",  DEC_SSTV },
  { "WEFAX",  "WEFAX - weather charts, 120 LPM",      DEC_WEFAX },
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
  { "SCOPE",   "SCOPE - main waterfall: audio or RF", true },
  { "INFO",    "INFO - radio information",       true },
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
// WEFAX stations: dial = published frequency - 1.9 kHz (USB)
static const Preset FAX_P[] = { {"DWD 3855",3853100},{"DWD 7880",7878100},{"DWD 13882",13880600},
                                {"GYA 2618",2616600},{"GYA 4610",4608100},{"GYA 8040",8038100},{"GYA 11086",11084600},
                                {"NMF 4235",4233100},{"NMF 6340",6338600},{"NMF 9110",9108100},
                                {"SVJ 4481",4479100},{"SVJ 8105",8103100},{"JMH 7795",7793100} };
// JS8Call dial frequencies (USB)
static const Preset JS8_P[] = { {"160",1842000},{"80",3578000},{"60",5357000},{"40",7078000},{"30",10130000},
                                {"20",14078000},{"17",18104000},{"15",21078000},{"12",24922000},{"10",28078000} };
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
    case DEC_WEFAX: return sizeof(FAX_P) / sizeof(FAX_P[0]);
    case DEC_JS8: return sizeof(JS8_P) / sizeof(JS8_P[0]);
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
    case DEC_WEFAX: return FAX_P[i];
    case DEC_JS8: return JS8_P[i];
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
  if(mode == DEC_RTTY || mode == DEC_NAVTEX || mode == DEC_SSTV || mode == DEC_WEFAX)
  {
    for(int i = 0; i < presetCount(mode); i++)
    {
      int32_t d = (int32_t)currentFrequency - (int32_t)presetAt(mode, i).hz;
      if(abs(d) <= 3000) return i;
    }
    if(mode == DEC_NAVTEX || mode == DEC_SSTV || mode == DEC_WEFAX) return -1;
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

static int faxStation = 1;       // WEFAX preset shown in the chip row

static void startDecoder(int mode, int preset)
{
  char title[24];
  snprintf(title, sizeof(title), "STARTING %s", modeName(mode));
  splash(title);
  if(preset < 0) preset = currentPreset(mode);
  if(preset >= 0) tuneUSB(presetAt(mode, preset).hz);
  else if(decoderIsText(mode) && mode != DEC_NAVTEX && currentMode != FM) setMode(USB);   // keep the dial
  else tuneUSB(presetAt(mode, mode == DEC_NAVTEX ? 0 : mode == DEC_WEFAX ? 1 : 3).hz);   // 518 kHz / DWD 7880 / 40 m
  decoderSetMode(decoderArg[mode]);
  if(mode == DEC_WEFAX && preset >= 0) faxStation = preset;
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
  else if(!strcmp(name, "JS8"))
  {
    spr.fillRoundRect(x + 2, y + 3, 18, 12, 4, c);
    spr.fillTriangle(x + 6, y + 14, x + 11, y + 14, x + 5, y + 19, c);
    spr.fillRoundRect(x + 13, y + 10, 17, 11, 4, c);
    spr.fillTriangle(x + 24, y + 20, x + 28, y + 20, x + 28, y + 25, c);
    spr.fillRoundRect(x + 15, y + 12, 13, 7, 3, bg);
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
  else if(!strcmp(name, "SCOPE"))
  {
    for(int i = 0; i < 5; i++) spr.drawFastHLine(x + 4, y + 18 + i, 24, c);
    spr.drawLine(x + 4, y + 17, x + 12, y + 15, c);
    spr.drawLine(x + 12, y + 15, x + 16, y + 4, c);
    spr.drawLine(x + 16, y + 4, x + 20, y + 15, c);
    spr.drawLine(x + 20, y + 15, x + 28, y + 17, c);
  }
  else { for(int i = -1; i <= 1; i++) spr.fillCircle(cx + i * 8, cy, 3, c); }
}

// 5x2 grid of icon tiles with a title line, like the GOLDENRADIO menus
// Icon colour per tile, like the coloured GOLDENRADIO icons
static uint16_t glyphColor(const char *n)
{
  if(!strcmp(n, "MAP") || !strcmp(n, "MEM") || !strcmp(n, "CW") || !strcmp(n, "RTTY")) return GC(30, 150, 60);
  if(!strcmp(n, "IMAGES") || !strcmp(n, "SSTV")) return GC(230, 120, 20);
  if(!strcmp(n, "LIGHT") || !strcmp(n, "WSPR")) return GC(235, 150, 0);
  if(!strcmp(n, "LOC")) return GC(220, 40, 40);
  if(!strcmp(n, "SCOPE")) return GC(200, 30, 60);
  if(!strcmp(n, "WEFAX") || !strcmp(n, "NAVTEX")) return GC(20, 110, 170);
  if(!strcmp(n, "JS8")) return GC(130, 60, 200);
  return GC(25, 90, 200);
}

static void drawTileGrid(const char *title, const char *const *names, const bool *enabled, int sel)
{
  spr.fillSprite(G_BG);
  text(title, 160, 2, G_YELLOW, FONT_SMALL, TC_DATUM);
  for(int i = 0; i < 10; i++)
  {
    int x = 4 + (i % 5) * 63, y = 22 + (i / 5) * 64;
    bool s = i == sel, en = enabled[i];
    uint16_t fill = s ? GC(255, 196, 40) : en ? GC(60, 150, 240) : GC(70, 100, 150);
    spr.fillRoundRect(x, y, 59, 60, 6, fill);
    spr.drawRoundRect(x, y, 59, 60, 6, s ? GC(255, 240, 160) : GC(150, 215, 255));
    uint16_t box = s ? GC(255, 236, 170) : en ? GC(225, 245, 255) : GC(150, 170, 200);
    spr.fillRoundRect(x + 11, y + 5, 37, 32, 5, box);
    drawGlyph(x + 13, y + 8, names[i], en ? glyphColor(names[i]) : GC(90, 100, 120), box);
    text(names[i], x + 29, y + 46, s ? GC(30, 20, 0) : en ? G_WHITE : GC(170, 185, 210), FONT_DEFAULT, TC_DATUM);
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
  char title[48];
  if(setTile == 8) snprintf(title, sizeof(title), "SCOPE - %s: %s", rfScopeModeName(rfScopeMode()), rfScopeModeHint(rfScopeMode()));
  else snprintf(title, sizeof(title), "%s", SET_TILES[setTile].desc);
  drawTileGrid(title, names, en, setTile);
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
    spr.fillRoundRect(x, y, 40, 48, 6, s ? G_GOLD : G_CHIP);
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
  return G_GREEN;
}

static void drawDecoderTop(int mode, const char *status)
{
  spr.fillRect(0, 0, 320, 36, G_BG);
  if(focus == F_MODE)
  {
    spr.fillRect(0, 0, 46, 15, G_GOLD);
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
    spr.fillRect(tx + 1, y, w - 2, 16, isCur ? G_GOLD : G_CHIP);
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
  drawDecoderTop(mode, mode == DEC_JS8 && decoderBusy() ? "DECODING" : "");
  if(mode == DEC_JS8) spr.fillRect(0, 15, 320 * decoderProgress() / 100, 2, G_GOLD);
  specDraw(0, 36, 320, 12, 0, mode == DEC_CW ? 1500 : 3000);
  spr.fillRect(0, 50, 320, 10, G_HDRROW);
  text(info[0] ? info : "Listening...", 4, 51, G_WHITE, FONT_DEFAULT);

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
    text(lines[idx % 48], 4, 62 + r * 10, GC(101, 240, 170), FONT_DEFAULT);
  }
  if(!n)
    text(mode == DEC_NAVTEX ? "NAVTEX broadcasts are scheduled; messages start with ZCZC"
         : mode == DEC_JS8 ? (clockAvailable() ? "JS8 messages appear after each 15 s slot"
                                               : "Clock not set: connect Wi-Fi or open /rx")
         : "Tune to a signal; the decoder finds the tone itself", 160, 100, G_DIM, FONT_DEFAULT, TC_DATUM);

  switch(focus)
  {
    case F_LIST: hintBar("PRESET", "SCROLL", "DECODER", "MAIN"); break;
    case F_BAND: hintBar("MODE", "PRESET", "DECODER", "MAIN"); break;
    case F_MODE: hintBar("DONE", "MODE", "DECODER", "MAIN"); break;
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
  text(sstvReceiving() ? "RECEIVING" : "LISTENING", 158, 38, sstvReceiving() ? G_GOLD : G_CYAN, FONT_SMALL);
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
    case F_LIST: hintBar("PRESET", "-", "DECODER", "MAIN"); break;
    case F_BAND: hintBar("MODE", "PRESET", "DECODER", "MAIN"); break;
    case F_MODE: hintBar("DONE", "MODE", "DECODER", "MAIN"); break;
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

//
// WEFAX: GOLDENRADIO-style chip row, chart, tuning bar
//
static int faxSel = 4;           // chip with the knob focus: 0 station .. 4 start/stop
static int faxScroll = 0;        // lines scrolled back from the newest

static void drawFaxView()
{
  spr.fillSprite(G_TABLE);
  spr.fillRect(0, 0, 320, 17, G_BAR);
  text("WEFAX", 3, 1, G_YELLOW, FONT_SMALL);
  char buf[40];
  snprintf(buf, sizeof(buf), "%lu.%lu kHz USB", (unsigned long)(currentFrequency / 1000), (unsigned long)(currentFrequency % 1000 / 100));
  text(buf, 58, 1, G_WHITE, FONT_SMALL);
  int st = faxState();
  static const char *const stName[] = { "WAIT SYNC", "PHASING", "RECEIVING", "STOPPED" };
  const char *stText = st == 0 && !faxAuto() ? "STOPPED" : stName[st];
  text(stText, 316, 1, st == 2 ? G_GREEN : G_YELLOW, FONT_SMALL, TR_DATUM);

  // Chip row: station, sync, IOC, LPM, start/stop
  char lpm[12];
  snprintf(lpm, sizeof(lpm), "LPM %d", faxLpm());
  bool running = st == 1 || st == 2;
  const char *chips[5] = { FAX_P[faxStation].label, faxAuto() ? "WAIT SYNC" : "MANUAL", "IOC 576", lpm, running ? "STOP" : "START" };
  static const int CW[] = { 74, 66, 58, 58, 64 };
  int x = 0;
  for(int i = 0; i < 5; i++)
  {
    bool s = i == faxSel;
    spr.fillRect(x + 1, 19, CW[i] - 2, 15, s ? G_GOLD : (i == 4 && running) ? GC(200, 70, 60) : G_CHIP);
    spr.drawRect(x + 1, 19, CW[i] - 2, 15, s ? G_YELLOW : G_EDGE);
    text(chips[i], x + CW[i] / 2, 23, s ? GC(30, 20, 0) : G_WHITE, FONT_DEFAULT, TC_DATUM);
    x += CW[i];
  }

  // Chart: 640 px lines shown at half width, newest at the bottom
  const uint8_t *px;
  int lines = 0;
  const int top = 36, h = 98;
  if(faxImage(&px, &lines) && lines)
  {
    int last = lines - 1 - faxScroll;
    if(last < 0) last = 0;
    for(int r = 0; r < h; r++)
    {
      int l = last - (h - 1 - r);
      if(l < 0) { spr.drawFastHLine(0, top + r, 320, GC(10, 14, 24)); continue; }
      const uint8_t *row = px + l * FAX_W;
      for(int c = 0; c < 320; c++)
      {
        uint8_t v = (row[c * 2] + row[c * 2 + 1]) >> 1;
        spr.drawPixel(c, top + r, ((v & 0xF8) << 8) | ((v & 0xFC) << 3) | (v >> 3));
      }
    }
    snprintf(buf, sizeof(buf), "%d lines", lines);
    text(buf, 316, top + 2, G_YELLOW, FONT_DEFAULT, TR_DATUM);
  }
  else
  {
    const char *msg = running ? "Waiting for picture lines..." : faxAuto() ? "Waiting for sync..." : "Press START to receive";
    text(msg, 160, top + 40, G_WHITE, FONT_SMALL, TC_DATUM);
  }

  // Tuning bar: fax tones should fill 1500-2300 Hz
  float in = specLevel(1500, 2300), out = (specLevel(600, 1300) + specLevel(2500, 3000)) / 2;
  bool ok = in > 0.25f && in > out + 0.12f;
  text(ok ? "TUNING OK" : "TUNING ?", 4, 139, ok ? G_GREEN : G_YELLOW, FONT_DEFAULT);
  int bx = 70, bw = 244;
  spr.fillRect(bx, 140, bw, 6, GC(20, 40, 90));
  for(int i = 0; i < bw; i++)
  {
    int hz = 1100 + i * 1600 / bw;
    float lv = specLevel(hz - 10, hz + 10);
    if(lv > 0.3f) spr.drawFastVLine(bx + i, 140, 6, lv > 0.6f ? G_GREEN : GC(60, 160, 80));
  }
  spr.drawFastVLine(bx + (1500 - 1100) * bw / 1600, 137, 12, G_WHITE);
  spr.drawFastVLine(bx + (2300 - 1100) * bw / 1600, 137, 12, G_WHITE);
  static const char *const hints[] = { "STATION", "SYNC", "IOC", "LPM", "START" };
  hintBar(faxSel == 4 ? (running ? "STOP" : "START") : hints[faxSel], "SELECT", "DECODER", "MAIN");
}

static bool faxRotate(int enc)
{
  faxSel = wrapIdx(faxSel, enc, 0, 4);
  return true;
}

static bool faxClick()
{
  switch(faxSel)
  {
    case 0:
      faxStation = (faxStation + 1) % (int)(sizeof(FAX_P) / sizeof(FAX_P[0]));
      tuneUSB(FAX_P[faxStation].hz);
      break;
    case 1: faxRequest(faxAuto() ? FAX_AUTO_OFF : FAX_AUTO_ON); break;
    case 2: break;   // only IOC 576 is used on HF
    case 3: faxRequest(FAX_LPM, faxLpm() == 120 ? 90 : faxLpm() == 90 ? 60 : 120); break;
    case 4: faxRequest(faxState() == 1 || faxState() == 2 ? FAX_STOP : FAX_START); faxScroll = 0; break;
  }
  return true;
}

static void drawTable()
{
  int mode = decoderMode();
  if(mode == DEC_SSTV) { drawSstvView(); return; }
  if(mode == DEC_WEFAX) { drawFaxView(); return; }
  if(decoderShowsText(mode)) { drawTextView(mode); return; }
  spr.fillSprite(G_TABLE);

  int last = decoderLastCount();
  char status[16];
  if(decoderBusy()) snprintf(status, sizeof(status), "DECODING");
  else if(last >= 0) snprintf(status, sizeof(status), "+%d MSG", last);
  else status[0] = 0;
  drawDecoderTop(mode, status);
  // Slot progress
  spr.fillRect(0, 15, 320 * decoderProgress() / 100, 2, G_GOLD);

  // Thin waterfall strip of the audio passband
  specDraw(0, 36, 320, 12, 0, 3000);

  // Column headings
  const int HY = 50, RY = 62, NR = 6, RH = 15;
  spr.fillRect(0, HY, 320, 10, G_HDRROW);
  text("dB", 14, HY + 1, G_WHITE, FONT_DEFAULT, TR_DATUM);
  text("Hz", 44, HY + 1, G_YELLOW, FONT_DEFAULT, TR_DATUM);
  text("MESSAGES", 50, HY + 1, G_WHITE, FONT_DEFAULT);
  text("COUNTRY", 186, HY + 1, G_CYAN, FONT_DEFAULT);
  if(*myLocator())
  {
    text("km", 282, HY + 1, G_WHITE, FONT_DEFAULT, TR_DATUM);
    text("AZ", 316, HY + 1, G_YELLOW, FONT_DEFAULT, TR_DATUM);
  }
  else text("set LOC", 316, HY + 1, G_YELLOW, FONT_DEFAULT, TR_DATUM);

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
  for(int r = 0; r < NR && scroll + r < n; r++)
  {
    const DecodeRow &d = rows[scroll + r];
    int y = RY + r * RH + 2;
    char tmp[40];
    snprintf(tmp, sizeof(tmp), "%d", d.snr);
    text(tmp, 14, y, G_WHITE, FONT_DEFAULT, TR_DATUM);
    snprintf(tmp, sizeof(tmp), "%u", d.df);
    text(tmp, 44, y, G_GREEN, FONT_DEFAULT, TR_DATUM);
    snprintf(tmp, sizeof(tmp), "%.22s", d.msg);
    text(tmp, 50, y, messageColor(d.msg), FONT_DEFAULT);

    char call[13], grid[7];
    messageStation(d.msg, call, grid);
    if(call[0] && !grid[0])
      for(int k = 0; k < nseen; k++) if(!strcmp(seen[k].call, call)) { strcpy(grid, seen[k].grid); break; }
    const char *country = call[0] ? callCountry(call) : "";
    const uint16_t *flag = flagFor(country);
    if(flag)
    {
      spr.pushImage(186, y - 2, FLAG_W, FLAG_H, (const lgfx::rgb565_t *)flag);
      spr.drawRect(185, y - 3, FLAG_W + 2, FLAG_H + 2, GC(40, 70, 130));
    }
    spr.setClipRect(0, 0, 262, 170);
    text(country, flag ? 210 : 186, y, G_CYAN, FONT_DEFAULT);
    spr.clearClipRect();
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
    text(msg, 160, 100, G_DIM, FONT_DEFAULT, TC_DATUM);
  }

  // Scroll bar
  if(n > NR)
  {
    int h = NR * RH * NR / n, y = RY + (NR * RH - h) * scroll / (n - NR > 0 ? n - NR : 1);
    spr.fillRect(318, y, 2, h, G_DIM);
  }

  switch(focus)
  {
    case F_LIST: hintBar("BAND", "SCROLL", "DECODER", "MAIN"); break;
    case F_BAND: hintBar("MODE", "BAND", "DECODER", "MAIN"); break;
    case F_MODE: hintBar("DONE", "MODE", "DECODER", "MAIN"); break;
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

//
// INFO pages
//
extern const char *const wifiModeDesc[];
static int infoPage = 0;
static constexpr int INFO_PAGES = 5;

static void infoRow(int row, const char *label, const char *value)
{
  int y = 20 + row * 21;
  spr.fillRect(2, y, 316, 19, row % 2 ? GC(20, 60, 170) : GC(30, 80, 200));
  text(label, 8, y + 5, G_YELLOW, FONT_DEFAULT);
  text(value, 112, y + 5, G_WHITE, FONT_DEFAULT);
}

static void drawInfo()
{
  spr.fillSprite(G_BG);
  spr.fillRect(0, 0, 320, 18, G_BAR);
  spr.fillCircle(9, 9, 7, G_YELLOW);
  spr.fillCircle(9, 9, 4, G_BAR);
  text("GoldenMini", 21, 2, G_WHITE, FONT_SMALL);
  static const char *const titles[] = { "PRODUCT", "NETWORK", "RADIO", "MEMORY", "DECODERS" };
  char buf[48];
  snprintf(buf, sizeof(buf), "%s  %d/%d", titles[infoPage], infoPage + 1, INFO_PAGES);
  text(buf, 316, 2, G_YELLOW, FONT_SMALL, TR_DATUM);
  switch(infoPage)
  {
    case 0:
    {
      uint8_t mac[6];
      esp_read_mac(mac, ESP_MAC_WIFI_STA);
      infoRow(0, "MODEL", "GOLDENMINI  ATS MINI V4");
      snprintf(buf, sizeof(buf), "ats-mini %d.%02d", VER_APP / 100, VER_APP % 100);
      infoRow(1, "FIRMWARE", buf);
      infoRow(2, "BUILD", __DATE__ " " __TIME__);
      snprintf(buf, sizeof(buf), "MINI-%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
      infoRow(3, "DEVICE ID", buf);
      infoRow(4, "DISPLAY", "320 x 170");
      infoRow(5, "RECEIVER", "SI4732 + ESP32-S3");
      break;
    }
    case 1:
    {
      int st = getWiFiStatus();
      infoRow(0, "MODE", wifiModeDesc[wifiModeIdx]);
      infoRow(1, "STATUS", st == 2 ? "CONNECTED" : st == 1 ? "AP CLIENT" : st == 0 ? "OFF" : "NOT CONNECTED");
      infoRow(2, "NETWORK", WiFi.status() == WL_CONNECTED ? WiFi.SSID().c_str() : "-");
      infoRow(3, "IP", WiFi.status() == WL_CONNECTED ? getWiFiIPAddress() : "-");
      infoRow(4, "ACCESS POINT", (WiFi.getMode() & WIFI_AP) ? "192.168.4.1" : "off");
      snprintf(buf, sizeof(buf), "%s.local", receiverHostname(receiverName).c_str());
      infoRow(5, "HOSTNAME", buf);
      break;
    }
    case 2:
    {
      char f[16], unit[4];
      freqText(f, sizeof(f), unit);
      snprintf(buf, sizeof(buf), "%s %s  %s", f, unit, bandModeDesc[currentMode]);
      infoRow(0, "FREQUENCY", buf);
      infoRow(1, "BAND", getCurrentBand()->bandName);
      snprintf(buf, sizeof(buf), "%u dBuV  SNR %u dB", rssi, snr);
      infoRow(2, "SIGNAL", buf);
      snprintf(buf, sizeof(buf), "%u", volume);
      infoRow(3, "VOLUME", buf);
      float v = batteryMonitor();
      snprintf(buf, sizeof(buf), "%.2f V", v);
      infoRow(4, "BATTERY", buf);
      AudioStats a = audioStats();
      snprintf(buf, sizeof(buf), a.running ? "%.1f dBFS" : "stopped", a.rmsDbfs);
      infoRow(5, "GPIO11 AUDIO", buf);
      break;
    }
    case 3:
    {
      snprintf(buf, sizeof(buf), "%u KB free", (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
      infoRow(0, "RAM", buf);
      snprintf(buf, sizeof(buf), "%u KB free", (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
      infoRow(1, "PSRAM", buf);
      snprintf(buf, sizeof(buf), "%u MHz", (unsigned)getCpuFrequencyMhz());
      infoRow(2, "CPU", buf);
      uint32_t up = millis() / 1000;
      snprintf(buf, sizeof(buf), "%luh %02lum %02lus", (unsigned long)(up / 3600), (unsigned long)(up / 60 % 60), (unsigned long)(up % 60));
      infoRow(3, "UPTIME", buf);
      utcText(buf, sizeof(buf), true);
      infoRow(4, "UTC CLOCK", clockAvailable() ? buf : "not set");
      infoRow(5, "LOCATOR", *myLocator() ? myLocator() : "not set (LOC)");
      break;
    }
    case 4:
    {
      static const char *const names[] = { "OFF", "FT8", "FT4", "WSPR", "CW", "RTTY", "PSK31", "NAVTEX", "SSTV" };
      infoRow(0, "DECODER", names[decoderMode()]);
      snprintf(buf, sizeof(buf), "%u", (unsigned)decoderLogCount());
      infoRow(1, "LOGGED SPOTS", buf);
      snprintf(buf, sizeof(buf), "%u bytes", (unsigned)decoderTextLogSize());
      infoRow(2, "TEXT LOG", buf);
      snprintf(buf, sizeof(buf), "%d", sstvImageCount());
      infoRow(3, "SSTV PICTURES", buf);
      infoRow(4, "EXPORT", "http://radio/rx  CSV, text");
      infoRow(5, "SOURCE", "github.com/zest988/goldenmini-fw");
      break;
    }
  }
  hintBar("MORE", "PAGE", "BACK");
}

//
// Wi-Fi setup: status, scan, saved networks, on-screen keyboard
//
enum WifiPage { W_MAIN, W_SCAN, W_SAVED, W_INFO, W_KEYS };
static WifiPage wifiPage = W_MAIN;
static int wifiSel = 0;
static bool scanning = false;
static int scanCount = 0;
static struct { char ssid[33]; int rssi; bool open; } scanList[16];
static char keySsid[33];
static char keyText[64];
static int keySel = 0;
static bool keyCaps = false, keySyms = false;
static int forgetArmed = -1;
static char wifiNote[40] = "";

static void savedNetworks(char ssids[3][33])
{
  Preferences p;
  for(int i = 0; i < 3; i++) ssids[i][0] = 0;
  if(!p.begin("network", true, STORAGE_PARTITION)) return;
  for(int i = 0; i < 3; i++)
  {
    char key[16];
    snprintf(key, sizeof(key), "wifissid%d", i + 1);
    strncpy(ssids[i], p.getString(key, "").c_str(), 32);
    ssids[i][32] = 0;
  }
  p.end();
}

static void saveNetwork(const char *ssid, const char *pass)
{
  char cur[3][33];
  savedNetworks(cur);
  int slot = -1;
  for(int i = 0; i < 3 && slot < 0; i++) if(!strcmp(cur[i], ssid)) slot = i;
  for(int i = 0; i < 3 && slot < 0; i++) if(!cur[i][0]) slot = i;
  Preferences p;
  if(!p.begin("network", false, STORAGE_PARTITION)) return;
  if(slot < 0)
  {
    // All three used: drop the oldest (slot 3) and put the new one first
    for(int i = 2; i > 0; i--)
    {
      char a[16], b[16];
      snprintf(a, sizeof(a), "wifissid%d", i + 1); snprintf(b, sizeof(b), "wifissid%d", i);
      p.putString(a, p.getString(b, ""));
      snprintf(a, sizeof(a), "wifipass%d", i + 1); snprintf(b, sizeof(b), "wifipass%d", i);
      p.putString(a, p.getString(b, ""));
    }
    slot = 0;
  }
  char key[16];
  snprintf(key, sizeof(key), "wifissid%d", slot + 1);
  p.putString(key, ssid);
  snprintf(key, sizeof(key), "wifipass%d", slot + 1);
  p.putString(key, pass);
  p.end();
  // Make sure the radio actually tries to join networks
  if(wifiModeIdx == NET_OFF || wifiModeIdx == NET_AP_ONLY || wifiModeIdx == NET_SYNC)
  {
    wifiModeIdx = NET_AP_CONNECT;
    prefsRequestSave(SAVE_SETTINGS);
  }
  netInit(wifiModeIdx);
}

static void forgetNetwork(int slot)
{
  Preferences p;
  if(!p.begin("network", false, STORAGE_PARTITION)) return;
  char key[16];
  snprintf(key, sizeof(key), "wifissid%d", slot + 1);
  p.putString(key, "");
  snprintf(key, sizeof(key), "wifipass%d", slot + 1);
  p.putString(key, "");
  p.end();
}

void wifiOpen()
{
  wifiPage = W_MAIN;
  wifiSel = 0;
  wifiNote[0] = 0;
  currentCmd = CMD_WIFI;
}

static void startScan()
{
  if(WiFi.getMode() == WIFI_MODE_NULL) WiFi.mode(WIFI_STA);
  WiFi.scanDelete();
  WiFi.scanNetworks(true, false);
  scanning = true;
  scanCount = 0;
  wifiSel = 0;
  wifiPage = W_SCAN;
}

static void pollScan()
{
  if(!scanning) return;
  int n = WiFi.scanComplete();
  if(n == WIFI_SCAN_RUNNING) return;
  scanning = false;
  scanCount = 0;
  for(int i = 0; i < n && scanCount < 16; i++)
  {
    String s = WiFi.SSID(i);
    if(!s.length()) continue;
    bool dup = false;
    for(int k = 0; k < scanCount && !dup; k++) dup = !strcmp(scanList[k].ssid, s.c_str());
    if(dup) continue;
    strncpy(scanList[scanCount].ssid, s.c_str(), 32);
    scanList[scanCount].ssid[32] = 0;
    scanList[scanCount].rssi = WiFi.RSSI(i);
    scanList[scanCount].open = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
    scanCount++;
  }
  WiFi.scanDelete();
}

// Keyboard layout (rows of keys); the last row holds the special keys
static const char *const KEYS_LOWER[] = { "1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm.@_" };
static const char *const KEYS_UPPER[] = { "1234567890", "QWERTYUIOP", "ASDFGHJKL-", "ZXCVBNM.@_" };
static const char *const KEYS_SYMS[]  = { "1234567890", "!#$%&*()=+", "/\\:;'\"<>?^", "[]{}|~`,.," };
static const char *const SPECIAL[] = { "ABC", "#+=", "SPACE", "DEL", "OK" };
static constexpr int KEY_COUNT = 40 + 5;

static void drawKeyboard()
{
  spr.fillSprite(G_BG);
  spr.fillRect(0, 0, 320, 18, G_BAR);
  text("PASSWORD", 6, 2, G_YELLOW, FONT_SMALL);
  text(keySsid, 316, 2, G_WHITE, FONT_SMALL, TR_DATUM);
  spr.fillRect(4, 21, 312, 17, GC(10, 30, 90));
  spr.drawRect(4, 21, 312, 17, G_EDGE);
  char shown[70];
  snprintf(shown, sizeof(shown), "%s_", keyText);
  text(shown, 8, 25, G_YELLOW, FONT_DEFAULT);
  char cnt[12];
  snprintf(cnt, sizeof(cnt), "%d/63", (int)strlen(keyText));
  text(cnt, 312, 25, G_DIM, FONT_DEFAULT, TR_DATUM);
  const char *const *rows = keySyms ? KEYS_SYMS : keyCaps ? KEYS_UPPER : KEYS_LOWER;
  for(int r = 0; r < 4; r++)
    for(int c = 0; c < 10; c++)
    {
      int idx = r * 10 + c, x = 4 + c * 31, y = 42 + r * 21;
      bool s = idx == keySel;
      spr.fillRoundRect(x, y, 29, 19, 3, s ? G_GOLD : GC(60, 150, 240));
      char k[2] = { rows[r][c], 0 };
      text(k, x + 15, y + 10, s ? GC(30, 20, 0) : G_WHITE, FONT_SMALL, MC_DATUM);
    }
  static const int SW[] = { 50, 50, 98, 50, 56 };
  int x = 4;
  for(int i = 0; i < 5; i++)
  {
    bool s = 40 + i == keySel;
    uint16_t fill = s ? G_GOLD : i == 4 ? GC(40, 170, 80) : i == 3 ? GC(200, 70, 60) : GC(30, 90, 190);
    spr.fillRoundRect(x, 127, SW[i] - 2, 21, 3, fill);
    text(SPECIAL[i], x + SW[i] / 2 - 1, 138, s ? GC(30, 20, 0) : G_WHITE, FONT_DEFAULT, MC_DATUM);
    x += SW[i];
  }
  hintBar("KEY", "SELECT", "BACK");
}

static void drawWifi()
{
  pollScan();
  if(wifiPage == W_KEYS) { drawKeyboard(); return; }
  spr.fillSprite(G_BG);
  spr.fillRect(0, 0, 320, 18, G_BAR);
  int st = getWiFiStatus();
  bool connected = WiFi.status() == WL_CONNECTED;
  const char *titles[] = { "WI-FI", "FIND NETWORKS", "SAVED NETWORKS", "NETWORK INFO" };
  text(titles[wifiPage], 6, 2, G_YELLOW, FONT_SMALL);
  text(connected ? "CONNECTED" : st == 0 ? "WI-FI OFF" : "NOT CONNECTED", 316, 2, connected ? G_GREEN : G_YELLOW, FONT_SMALL, TR_DATUM);
  char saved[3][33];
  savedNetworks(saved);
  int nsaved = 0;
  for(int i = 0; i < 3; i++) if(saved[i][0]) nsaved++;
  char buf[64];

  if(wifiPage == W_MAIN)
  {
    if(connected)
    {
      text(WiFi.SSID().c_str(), 8, 24, G_WHITE, FONT_SMALL);
      char t[12];
      utcText(t, sizeof(t), false);
      snprintf(buf, sizeof(buf), "IP %s   UTC TIME: %s", getWiFiIPAddress(), clockAvailable() ? t : "--");
      text(buf, 8, 44, G_WHITE, FONT_DEFAULT);
    }
    else
    {
      text(nsaved ? "Not connected to a network." : "No saved networks.", 8, 24, G_WHITE, FONT_SMALL);
      text(nsaved ? "Mode: " : "Press FIND NETWORKS.", 8, 44, G_WHITE, FONT_DEFAULT);
      if(nsaved) text(wifiModeDesc[wifiModeIdx], 44, 44, G_WHITE, FONT_DEFAULT);
    }
    snprintf(buf, sizeof(buf), "SAVED NETWORKS: %d / 3", nsaved);
    text(buf, 8, 56, G_WHITE, FONT_DEFAULT);
    if(wifiNote[0]) text(wifiNote, 316, 56, G_YELLOW, FONT_DEFAULT, TR_DATUM);
    static const char *const btn[] = { "FIND NETWORKS", "SAVED", "NETWORK INFO" };
    for(int i = 0; i < 3; i++)
    {
      int x = i == 2 ? 6 : 6 + i * 157, y = i == 2 ? 106 : 72, w = i == 2 ? 308 : 151;
      bool s = i == wifiSel;
      spr.fillRoundRect(x, y, w, 28, 4, s ? G_GOLD : i == 1 ? GC(40, 170, 80) : GC(60, 150, 240));
      text(btn[i], x + w / 2, y + 14, s ? GC(30, 20, 0) : G_WHITE, FONT_SMALL, MC_DATUM);
    }
    hintBar("OPEN", "SELECT", "BACK");
    return;
  }
  if(wifiPage == W_SCAN)
  {
    if(scanning) { text("Scanning...", 160, 80, G_WHITE, FONT_SMALL, TC_DATUM); hintBar("-", "-", "BACK"); return; }
    if(!scanCount) { text("No networks found", 160, 80, G_WHITE, FONT_SMALL, TC_DATUM); hintBar("RESCAN", "-", "BACK"); return; }
    int first = wifiSel > 5 ? wifiSel - 5 : 0;
    for(int r = 0; r < 6 && first + r < scanCount; r++)
    {
      int i = first + r, y = 21 + r * 21;
      bool s = i == wifiSel;
      spr.fillRect(2, y, 316, 19, s ? G_GOLD : r % 2 ? GC(20, 60, 170) : GC(30, 80, 200));
      text(scanList[i].ssid, 8, y + 5, s ? GC(30, 20, 0) : G_WHITE, FONT_DEFAULT);
      int bars = scanList[i].rssi > -55 ? 4 : scanList[i].rssi > -67 ? 3 : scanList[i].rssi > -78 ? 2 : 1;
      for(int b = 0; b < 4; b++)
        spr.fillRect(292 + b * 5, y + 14 - b * 3, 3, 3 + b * 3, b < bars ? (s ? GC(30, 20, 0) : G_GREEN) : GC(80, 110, 160));
      if(!scanList[i].open) text("*", 280, y + 5, s ? GC(30, 20, 0) : G_YELLOW, FONT_DEFAULT);
    }
    hintBar("CONNECT", "SELECT", "BACK");
    return;
  }
  if(wifiPage == W_SAVED)
  {
    for(int i = 0; i < 3; i++)
    {
      int y = 24 + i * 30;
      bool s = i == wifiSel;
      spr.fillRoundRect(6, y, 308, 26, 4, s ? G_GOLD : GC(30, 80, 200));
      snprintf(buf, sizeof(buf), "%d. %s", i + 1, saved[i][0] ? saved[i] : "(empty)");
      text(buf, 14, y + 8, s ? GC(30, 20, 0) : G_WHITE, FONT_SMALL);
      if(s && saved[i][0]) text(forgetArmed == i ? "CLICK TO FORGET" : "", 306, y + 9, GC(150, 20, 20), FONT_DEFAULT, TR_DATUM);
    }
    hintBar(forgetArmed == wifiSel ? "FORGET" : "SELECT", "NETWORK", "BACK");
    return;
  }
  // W_INFO
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  infoRow(0, "MODE", wifiModeDesc[wifiModeIdx]);
  infoRow(1, "NETWORK", connected ? WiFi.SSID().c_str() : "-");
  infoRow(2, "IP", connected ? getWiFiIPAddress() : "-");
  char sig[16];
  snprintf(sig, sizeof(sig), "%d dBm", connected ? (int)WiFi.RSSI() : 0);
  infoRow(3, "SIGNAL", connected ? sig : "-");
  infoRow(4, "ACCESS POINT", (WiFi.getMode() & WIFI_AP) ? "192.168.4.1" : "off");
  infoRow(5, "MAC", buf);
  hintBar("-", "-", "BACK");
}

static bool wifiRotate(int enc)
{
  switch(wifiPage)
  {
    case W_MAIN: wifiSel = wrapIdx(wifiSel, enc, 0, 2); break;
    case W_SCAN: if(scanCount) wifiSel = constrain(wifiSel + enc, 0, scanCount - 1); break;
    case W_SAVED: wifiSel = wrapIdx(wifiSel, enc, 0, 2); forgetArmed = -1; break;
    case W_KEYS: keySel = wrapIdx(keySel, enc, 0, KEY_COUNT - 1); break;
    default: break;
  }
  return true;
}

// Back one level; from the main page back to the radio
static bool wifiBack()
{
  if(wifiPage == W_MAIN) currentCmd = CMD_NONE;
  else if(wifiPage == W_KEYS) wifiPage = W_SCAN;
  else { wifiPage = W_MAIN; wifiSel = 0; }
  return true;
}

static bool wifiClick(bool shortPress)
{
  if(shortPress) return false;      // a 2 s hold goes back
  switch(wifiPage)
  {
    case W_MAIN:
      if(wifiSel == 0) startScan();
      else if(wifiSel == 1) { wifiPage = W_SAVED; wifiSel = 0; forgetArmed = -1; }
      else wifiPage = W_INFO;
      break;
    case W_SCAN:
      if(scanning) break;
      if(!scanCount) { startScan(); break; }
      strcpy(keySsid, scanList[wifiSel].ssid);
      if(scanList[wifiSel].open)
      {
        saveNetwork(keySsid, "");
        snprintf(wifiNote, sizeof(wifiNote), "Joining %.20s", keySsid);
        wifiPage = W_MAIN; wifiSel = 0;
        break;
      }
      keyText[0] = 0; keySel = 11; keyCaps = false; keySyms = false;
      wifiPage = W_KEYS;
      break;
    case W_SAVED:
    {
      char saved[3][33];
      savedNetworks(saved);
      if(!saved[wifiSel][0]) break;
      if(forgetArmed == wifiSel) { forgetNetwork(wifiSel); forgetArmed = -1; }
      else forgetArmed = wifiSel;
      break;
    }
    case W_KEYS:
    {
      size_t len = strlen(keyText);
      if(keySel < 40)
      {
        const char *const *rows = keySyms ? KEYS_SYMS : keyCaps ? KEYS_UPPER : KEYS_LOWER;
        if(len < 63) { keyText[len] = rows[keySel / 10][keySel % 10]; keyText[len + 1] = 0; }
      }
      else switch(keySel - 40)
      {
        case 0: keyCaps = !keyCaps; keySyms = false; break;
        case 1: keySyms = !keySyms; break;
        case 2: if(len < 63) { keyText[len] = ' '; keyText[len + 1] = 0; } break;
        case 3: if(len) keyText[len - 1] = 0; break;
        case 4:
          saveNetwork(keySsid, keyText);
          snprintf(wifiNote, sizeof(wifiNote), "Joining %.20s", keySsid);
          wifiPage = W_MAIN; wifiSel = 0;
          break;
      }
      break;
    }
    default:
      break;
  }
  return true;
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
    case CMD_WIFI:    drawWifi(); break;
    case CMD_INFO:    drawInfo(); break;
    default:          drawTable(); break;
  }
}

// Hold 2 s: back one level, or open the settings tiles from the main screen
bool goldenLongPress()
{
  if(uiLayoutIdx != UI_GOLDEN && currentCmd == CMD_NONE) return false;
  switch(currentCmd)
  {
    case CMD_WIFI:
      return wifiBack();
    case CMD_DECODE:
      currentCmd = CMD_DECPICK;
      return true;
    case CMD_DECPICK: case CMD_GSET: case CMD_LOCEDIT:
    case CMD_MAP: case CMD_IMAGES: case CMD_INFO:
      currentCmd = CMD_NONE;
      return true;
    case CMD_NONE: case CMD_TUNE:
      if(uiLayoutIdx != UI_GOLDEN) return false;
      goldenSettingsOpen();
      return true;
    default:
      currentCmd = CMD_NONE;     // close a chip drop-down
      return true;
  }
}

// Medium press on the main screen: memories
bool goldenMediumPress()
{
  if(uiLayoutIdx != UI_GOLDEN) return false;
  if(currentCmd == CMD_DECODE) { currentCmd = CMD_NONE; return true; }
  if(currentCmd != CMD_NONE && currentCmd != CMD_TUNE) return false;
  menuIdx = 7;
  currentCmd = CMD_MENU;
  clickHandler(CMD_MENU, false);
  return true;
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
  if(cmd == CMD_WIFI)    return wifiRotate(enc);
  if(cmd == CMD_INFO)    { infoPage = wrapIdx(infoPage, enc, 0, INFO_PAGES - 1); return true; }
  if(cmd == CMD_LOCEDIT)
  {
    const char *set = locChars(locPos);
    const char *p = strchr(set, locEdit[locPos]);
    int idx = p ? p - set : 0;
    locEdit[locPos] = set[wrapIdx(idx, enc, 0, strlen(set) - 1)];
    return true;
  }
  if(cmd == CMD_DECODE && decoderMode() == DEC_WEFAX) return faxRotate(enc);
  switch(focus)
  {
    case F_LIST:
      // Text view scrolls back in time; the table scrolls down the list
      scroll = constrain(scroll + (decoderShowsText(decoderMode()) ? -enc : enc), 0, 47);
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
  if(cmd == CMD_WIFI) return wifiClick(shortPress);
  // A 2 s hold goes back (goldenLongPress); a medium press does nothing here
  if(shortPress) return false;
  if(cmd == CMD_DECODE && decoderMode() == DEC_WEFAX) return faxClick();
  if(cmd == CMD_INFO) { settingsIdx = 0; currentCmd = CMD_SETTINGS; return true; }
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
      case 5: wifiOpen(); break;
      case 6: currentCmd = CMD_BRT; break;
      case 1: currentCmd = CMD_MAP; break;
      case 2: imageIdx = 0; currentCmd = CMD_IMAGES; break;
      case 7: locatorOpen(); break;
      case 9: infoPage = 0; currentCmd = CMD_INFO; break;
      case 8:
        rfScopeSetMode(rfScopeMode() + 1);
        statusShow("Waterfall", rfScopeModeName(rfScopeMode()));
        break;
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

  // RF waterfall on the main screen: only with no decoder running and nobody
  // listening on /rx, since each sweep retunes the receiver for a moment
  bool rfShown = uiLayoutIdx == UI_GOLDEN && currentCmd != CMD_DECODE &&
                 decoderMode() == DEC_OFF && rfScopeActive();
  bool rfRow = rfScopeTick(rfShown && !sleepOn() && rxWebClients() == 0 &&
                           (currentCmd == CMD_NONE || currentCmd == CMD_TUNE));

  bool want = !sleepOn() && !waterfallBlocked && currentCmd != CMD_SCAN && !rfShown &&
              (uiLayoutIdx == UI_GOLDEN || currentCmd == CMD_DECODE);
  specEnable(want);
  bool redraw = specTick() && currentCmd != CMD_DECPICK && currentCmd != CMD_GSET &&
                currentCmd != CMD_LOCEDIT && currentCmd != CMD_MAP && currentCmd != CMD_WIFI &&
                currentCmd != CMD_INFO && currentCmd != CMD_IMAGES;
  redraw |= rfRow && (currentCmd == CMD_NONE || currentCmd == CMD_TUNE);

  // Decoder table: refresh on new results and once a second for clock/progress
  if(currentCmd == CMD_WIFI || currentCmd == CMD_INFO)
  {
    static uint32_t lastMs = 0;
    if(millis() - lastMs > (scanning ? 300 : 1000)) { lastMs = millis(); redraw = true; }
  }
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
