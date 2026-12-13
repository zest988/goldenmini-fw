#include "CallInfo.h"
#include "Storage.h"

#include <Arduino.h>
#include <Preferences.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

// Longest-prefix table of common callsign prefixes. Names are kept to 11
// characters so they fit the decoder table on the radio's screen.
struct PrefixEntry { const char *prefix; const char *country; };

static const PrefixEntry PREFIXES[] =
{
  // Middle East
  {"YI","Iraq"},{"4X","Israel"},{"4Z","Israel"},{"A4","Oman"},{"A6","UAE"},{"A7","Qatar"},
  {"A9","Bahrain"},{"9K","Kuwait"},{"HZ","Saudi Arab."},{"7Z","Saudi Arab."},{"8Z","Saudi Arab."},
  {"EP","Iran"},{"EQ","Iran"},{"TA","Turkey"},{"TB","Turkey"},{"TC","Turkey"},{"YM","Turkey"},
  {"YK","Syria"},{"OD","Lebanon"},{"JY","Jordan"},{"7O","Yemen"},{"5B","Cyprus"},{"C4","Cyprus"},
  {"H2","Cyprus"},{"P3","Cyprus"},{"ZC4","UK Bases Cy"},
  // Africa
  {"SU","Egypt"},{"5A","Libya"},{"3V","Tunisia"},{"7X","Algeria"},{"CN","Morocco"},{"ST","Sudan"},
  {"ET","Ethiopia"},{"5Z","Kenya"},{"5H","Tanzania"},{"5X","Uganda"},{"ZS","South Afr."},
  {"ZR","South Afr."},{"ZU","South Afr."},{"Z2","Zimbabwe"},{"9J","Zambia"},{"5N","Nigeria"},
  {"9G","Ghana"},{"6W","Senegal"},{"D2","Angola"},{"V5","Namibia"},{"A2","Botswana"},
  {"C9","Mozambique"},{"5R","Madagascar"},{"3B8","Mauritius"},{"FR","Reunion"},{"D4","Cape Verde"},
  {"TU","Ivory Coast"},{"TZ","Mali"},{"6V","Senegal"},{"9Q","DR Congo"},{"TR","Gabon"},
  {"TJ","Cameroon"},{"5U","Niger"},{"XT","Burkina F."},{"J2","Djibouti"},{"6O","Somalia"},
  {"7Q","Malawi"},{"9X","Rwanda"},{"9U","Burundi"},{"S7","Seychelles"},{"EL","Liberia"},
  {"9L","Sierra Leon"},{"3X","Guinea"},{"C5","Gambia"},{"5T","Mauritania"},{"S0","W. Sahara"},
  // Western Europe
  {"EA","Spain"},{"EB","Spain"},{"EC","Spain"},{"ED","Spain"},{"EE","Spain"},{"EF","Spain"},
  {"EG","Spain"},{"EH","Spain"},{"EA6","Balearic"},{"EA8","Canary Is."},{"EA9","Ceuta"},
  {"CT","Portugal"},{"CQ","Portugal"},{"CR","Portugal"},{"CS","Portugal"},{"CT3","Madeira"},{"CU","Azores"},
  {"F","France"},{"TM","France"},{"TK","Corsica"},{"G","England"},{"M","England"},{"2E","England"},
  {"GM","Scotland"},{"MM","Scotland"},{"2M","Scotland"},{"GW","Wales"},{"MW","Wales"},{"2W","Wales"},
  {"GI","N. Ireland"},{"MI","N. Ireland"},{"2I","N. Ireland"},{"GD","Isle of Man"},{"MD","Isle of Man"},
  {"GJ","Jersey"},{"MJ","Jersey"},{"GU","Guernsey"},{"MU","Guernsey"},
  {"EI","Ireland"},{"EJ","Ireland"},{"ON","Belgium"},{"OO","Belgium"},{"OP","Belgium"},{"OQ","Belgium"},
  {"OR","Belgium"},{"OS","Belgium"},{"OT","Belgium"},{"PA","Netherlands"},{"PB","Netherlands"},
  {"PC","Netherlands"},{"PD","Netherlands"},{"PE","Netherlands"},{"PF","Netherlands"},
  {"PG","Netherlands"},{"PH","Netherlands"},{"PI","Netherlands"},{"LX","Luxembourg"},
  {"DA","Germany"},{"DB","Germany"},{"DC","Germany"},{"DD","Germany"},{"DF","Germany"},
  {"DG","Germany"},{"DH","Germany"},{"DJ","Germany"},{"DK","Germany"},{"DL","Germany"},
  {"DM","Germany"},{"DN","Germany"},{"DO","Germany"},{"DP","Germany"},{"DQ","Germany"},{"DR","Germany"},
  {"OE","Austria"},{"HB","Switzerland"},{"HE","Switzerland"},{"HB0","Liechtenst."},
  {"I","Italy"},{"IS0","Sardinia"},{"IM0","Sardinia"},{"9H","Malta"},{"ZB","Gibraltar"},
  {"C3","Andorra"},{"3A","Monaco"},{"T7","San Marino"},{"HV","Vatican"},{"1A","SMOM"},
  // Northern Europe
  {"OH","Finland"},{"OF","Finland"},{"OG","Finland"},{"OI","Finland"},{"OH0","Aland Is."},{"OJ0","Market Reef"},
  {"SM","Sweden"},{"SA","Sweden"},{"SB","Sweden"},{"SC","Sweden"},{"SD","Sweden"},{"SE","Sweden"},
  {"SF","Sweden"},{"SG","Sweden"},{"SH","Sweden"},{"SI","Sweden"},{"SJ","Sweden"},{"SK","Sweden"},
  {"SL","Sweden"},{"7S","Sweden"},{"8S","Sweden"},{"LA","Norway"},{"LB","Norway"},{"LC","Norway"},
  {"LG","Norway"},{"LI","Norway"},{"LJ","Norway"},{"LN","Norway"},{"JW","Svalbard"},{"JX","Jan Mayen"},
  {"OZ","Denmark"},{"OU","Denmark"},{"OV","Denmark"},{"5P","Denmark"},{"5Q","Denmark"},
  {"TF","Iceland"},{"OY","Faroe Is."},{"OX","Greenland"},
  {"LY","Lithuania"},{"YL","Latvia"},{"ES","Estonia"},
  // Central / Eastern Europe
  {"SP","Poland"},{"SQ","Poland"},{"SN","Poland"},{"SO","Poland"},{"SR","Poland"},{"3Z","Poland"},{"HF","Poland"},
  {"OK","Czechia"},{"OL","Czechia"},{"OM","Slovakia"},{"HA","Hungary"},{"HG","Hungary"},
  {"YO","Romania"},{"YP","Romania"},{"YQ","Romania"},{"YR","Romania"},{"LZ","Bulgaria"},
  {"9A","Croatia"},{"S5","Slovenia"},{"E7","Bosnia"},{"YU","Serbia"},{"YT","Serbia"},{"4O","Montenegro"},
  {"Z3","N. Macedon."},{"ZA","Albania"},{"Z6","Kosovo"},
  {"SV","Greece"},{"SW","Greece"},{"SX","Greece"},{"SY","Greece"},{"SZ","Greece"},{"J4","Greece"},
  {"SV5","Dodecanese"},{"SV9","Crete"},
  {"UR","Ukraine"},{"US","Ukraine"},{"UT","Ukraine"},{"UU","Ukraine"},{"UV","Ukraine"},{"UW","Ukraine"},
  {"UX","Ukraine"},{"UY","Ukraine"},{"UZ","Ukraine"},{"EM","Ukraine"},{"EN","Ukraine"},{"EO","Ukraine"},
  {"EU","Belarus"},{"EV","Belarus"},{"EW","Belarus"},{"ER","Moldova"},
  {"4L","Georgia"},{"EK","Armenia"},{"4J","Azerbaijan"},{"4K","Azerbaijan"},
  {"UN","Kazakhstan"},{"UP","Kazakhstan"},{"UQ","Kazakhstan"},{"EX","Kyrgyzstan"},{"EY","Tajikistan"},
  {"EZ","Turkmenist."},{"UK","Uzbekistan"},
  // Asia
  {"YA","Afghanistan"},{"T6","Afghanistan"},{"AP","Pakistan"},{"VU","India"},{"AT","India"},
  {"4S","Sri Lanka"},{"S2","Bangladesh"},{"9N","Nepal"},{"A5","Bhutan"},{"XZ","Myanmar"},
  {"HS","Thailand"},{"E2","Thailand"},{"XV","Vietnam"},{"3W","Vietnam"},{"XU","Cambodia"},{"XW","Laos"},
  {"9M2","W. Malaysia"},{"9M4","W. Malaysia"},{"9M6","E. Malaysia"},{"9M8","E. Malaysia"},{"9W","Malaysia"},
  {"9V","Singapore"},{"YB","Indonesia"},{"YC","Indonesia"},{"YD","Indonesia"},{"YE","Indonesia"},
  {"YF","Indonesia"},{"YG","Indonesia"},{"YH","Indonesia"},{"8A","Indonesia"},
  {"DU","Philippines"},{"DV","Philippines"},{"DW","Philippines"},{"DX","Philippines"},
  {"DY","Philippines"},{"DZ","Philippines"},{"4F","Philippines"},{"4G","Philippines"},
  {"4H","Philippines"},{"4I","Philippines"},
  {"B","China"},{"BV","Taiwan"},{"BX","Taiwan"},{"BM","Taiwan"},{"BN","Taiwan"},{"BO","Taiwan"},
  {"BP","Taiwan"},{"BQ","Taiwan"},{"BU","Taiwan"},{"BW","Taiwan"},{"VR","Hong Kong"},{"XX9","Macao"},
  {"HL","South Korea"},{"DS","South Korea"},{"DT","South Korea"},{"6K","South Korea"},
  {"6L","South Korea"},{"6M","South Korea"},{"6N","South Korea"},{"P5","North Korea"},
  {"JA","Japan"},{"JE","Japan"},{"JF","Japan"},{"JG","Japan"},{"JH","Japan"},{"JI","Japan"},
  {"JJ","Japan"},{"JK","Japan"},{"JL","Japan"},{"JM","Japan"},{"JN","Japan"},{"JO","Japan"},
  {"JP","Japan"},{"JQ","Japan"},{"JR","Japan"},{"JS","Japan"},{"7J","Japan"},{"7K","Japan"},
  {"7L","Japan"},{"7M","Japan"},{"7N","Japan"},{"8J","Japan"},{"8N","Japan"},
  {"JT","Mongolia"},{"JU","Mongolia"},{"JV","Mongolia"},
  // Oceania
  {"VK","Australia"},{"ZL","New Zealand"},{"P2","Papua N.G."},{"FK","N. Caledon."},{"FO","Fr. Polynes"},
  {"KH6","Hawaii"},{"AH6","Hawaii"},{"NH6","Hawaii"},{"WH6","Hawaii"},{"KH2","Guam"},{"3D2","Fiji"},
  {"A3","Tonga"},{"5W","Samoa"},{"E5","Cook Is."},{"V7","Marshall Is"},{"T8","Palau"},{"4W","Timor-Leste"},
  // North America
  {"K","USA"},{"N","USA"},{"W","USA"},{"AA","USA"},{"AB","USA"},{"AC","USA"},{"AD","USA"},{"AE","USA"},
  {"AF","USA"},{"AG","USA"},{"AI","USA"},{"AJ","USA"},{"AK","USA"},
  {"KL7","Alaska"},{"AL7","Alaska"},{"NL7","Alaska"},{"WL7","Alaska"},{"KP4","Puerto Rico"},
  {"NP4","Puerto Rico"},{"WP4","Puerto Rico"},{"KP3","Puerto Rico"},
  {"VE","Canada"},{"VA","Canada"},{"VO","Canada"},{"VY","Canada"},{"CY","Canada"},{"CF","Canada"},
  {"XE","Mexico"},{"XF","Mexico"},{"4A","Mexico"},{"6D","Mexico"},
  {"TI","Costa Rica"},{"HP","Panama"},{"YN","Nicaragua"},{"HR","Honduras"},{"TG","Guatemala"},
  {"YS","El Salvador"},{"CO","Cuba"},{"CM","Cuba"},{"CL","Cuba"},{"T4","Cuba"},{"HI","Dominican R"},
  {"HH","Haiti"},{"6Y","Jamaica"},{"V3","Belize"},{"8P","Barbados"},{"9Y","Trinidad"},{"9Z","Trinidad"},
  {"PJ2","Curacao"},{"P4","Aruba"},{"FM","Martinique"},{"FG","Guadeloupe"},{"J3","Grenada"},
  // South America
  {"PY","Brazil"},{"PP","Brazil"},{"PQ","Brazil"},{"PR","Brazil"},{"PS","Brazil"},{"PT","Brazil"},
  {"PU","Brazil"},{"PV","Brazil"},{"PW","Brazil"},{"PX","Brazil"},{"ZV","Brazil"},{"ZW","Brazil"},
  {"ZX","Brazil"},{"ZY","Brazil"},{"ZZ","Brazil"},
  {"LU","Argentina"},{"LO","Argentina"},{"LP","Argentina"},{"LQ","Argentina"},{"LR","Argentina"},
  {"LS","Argentina"},{"LT","Argentina"},{"LV","Argentina"},{"LW","Argentina"},{"AY","Argentina"},{"AZ","Argentina"},
  {"CE","Chile"},{"CA","Chile"},{"CB","Chile"},{"CC","Chile"},{"CD","Chile"},{"XQ","Chile"},{"XR","Chile"},{"3G","Chile"},
  {"CX","Uruguay"},{"CV","Uruguay"},{"CW","Uruguay"},{"ZP","Paraguay"},{"CP","Bolivia"},
  {"OA","Peru"},{"OB","Peru"},{"OC","Peru"},{"4T","Peru"},{"HC","Ecuador"},{"HD","Ecuador"},
  {"HK","Colombia"},{"HJ","Colombia"},{"5J","Colombia"},{"5K","Colombia"},
  {"YV","Venezuela"},{"YW","Venezuela"},{"YX","Venezuela"},{"YY","Venezuela"},{"4M","Venezuela"},
  {"8R","Guyana"},{"PZ","Suriname"},{"FY","Fr. Guiana"},
};

static bool isRussian(const char *c)
{
  if(c[0] == 'R') return true;
  return c[0] == 'U' && c[1] >= 'A' && c[1] <= 'I';
}

// Choose the part of a compound call (EA8/DL1ABC, DL1ABC/P) that carries the prefix
static void basePrefix(const char *call, char *out, size_t outLen)
{
  const char *slash = strchr(call, '/');
  if(!slash)
  {
    strncpy(out, call, outLen - 1);
    out[outLen - 1] = 0;
    return;
  }
  size_t a = slash - call;
  const char *rest = slash + 1;
  const char *slash2 = strchr(rest, '/');
  size_t b = slash2 ? (size_t)(slash2 - rest) : strlen(rest);
  // Portable/mobile suffixes keep the home call
  bool suffixOnly = b <= 2 || !strncmp(rest, "QRP", 3) || !strncmp(rest, "MM", 2);
  const char *src = call; size_t n = a;
  if(!suffixOnly && b < a) { src = rest; n = b; }
  else if(a <= 3 && b > a) { src = call; n = a; }
  if(n >= outLen) n = outLen - 1;
  memcpy(out, src, n);
  out[n] = 0;
}

const char *callCountry(const char *call)
{
  if(!call || !*call || *call == '<') return "";
  char c[14];
  basePrefix(call, c, sizeof(c));
  for(char *p = c; *p; p++) *p = toupper(*p);

  if(isRussian(c))
  {
    // Asiatic Russia uses call areas 8, 9 and 0
    const char *d = c;
    while(*d && !isdigit(*d)) d++;
    return (*d == '8' || *d == '9' || *d == '0') ? "Asiatic Rus" : "Russia";
  }

  const char *best = "";
  size_t bestLen = 0;
  for(const PrefixEntry &e : PREFIXES)
  {
    size_t n = strlen(e.prefix);
    if(n > bestLen && !strncmp(c, e.prefix, n)) { best = e.country; bestLen = n; }
  }
  return best;
}

bool gridToLatLon(const char *g, float *lat, float *lon)
{
  if(!g || strlen(g) < 4) return false;
  char a = toupper(g[0]), b = toupper(g[1]);
  if(a < 'A' || a > 'R' || b < 'A' || b > 'R' || !isdigit(g[2]) || !isdigit(g[3])) return false;
  float lo = (a - 'A') * 20.0f - 180.0f + (g[2] - '0') * 2.0f;
  float la = (b - 'A') * 10.0f - 90.0f + (g[3] - '0');
  if(strlen(g) >= 6 && isalpha(g[4]) && isalpha(g[5]))
  {
    lo += (toupper(g[4]) - 'A') / 12.0f + 1.0f / 24.0f;
    la += (toupper(g[5]) - 'A') / 24.0f + 1.0f / 48.0f;
  }
  else { lo += 1.0f; la += 0.5f; }
  *lat = la; *lon = lo;
  return true;
}

bool gridDistance(const char *from, const char *to, int *km, int *azimuth)
{
  float la1, lo1, la2, lo2;
  if(!gridToLatLon(from, &la1, &lo1) || !gridToLatLon(to, &la2, &lo2)) return false;
  const float r = (float)M_PI / 180.0f;
  float p1 = la1 * r, p2 = la2 * r, dl = (lo2 - lo1) * r;
  float s = sinf((p2 - p1) / 2), t = sinf(dl / 2);
  float h = s * s + cosf(p1) * cosf(p2) * t * t;
  *km = (int)lrintf(12742.0f * asinf(sqrtf(fminf(1.0f, h))));
  float y = sinf(dl) * cosf(p2);
  float x = cosf(p1) * sinf(p2) - sinf(p1) * cosf(p2) * cosf(dl);
  int az = (int)lrintf(atan2f(y, x) / r);
  *azimuth = (az + 360) % 360;
  return true;
}

static bool isGrid4(const char *w)
{
  return strlen(w) == 4 && w[0] >= 'A' && w[0] <= 'R' && w[1] >= 'A' && w[1] <= 'R' &&
         isdigit(w[2]) && isdigit(w[3]) && strcmp(w, "RR73");
}

static bool looksLikeCall(const char *w)
{
  size_t n = strlen(w);
  if(n < 3 || n > 12 || w[0] == '<') return false;
  bool digit = false, alpha = false;
  for(const char *p = w; *p; p++)
  {
    if(isdigit(*p)) digit = true;
    else if(isalpha(*p)) alpha = true;
    else if(*p != '/') return false;
  }
  return digit && alpha;
}

void messageStation(const char *msg, char *call, char *grid)
{
  call[0] = grid[0] = 0;
  char words[6][14];
  int n = 0;
  const char *p = msg;
  while(*p && n < 6)
  {
    while(*p == ' ') p++;
    if(!*p) break;
    int k = 0;
    while(*p && *p != ' ') { if(k < 13) words[n][k++] = *p; p++; }
    words[n][k] = 0;
    n++;
  }
  if(!n) return;

  int idx;
  size_t w0 = strlen(words[0]);
  if(w0 > 1 && words[0][w0 - 1] == ':')
  {
    // JS8: "CALL: ..." with the sender first
    words[0][w0 - 1] = 0;
    idx = 0;
  }
  else if(!strcmp(words[0], "CQ"))
  {
    // "CQ CALL GRID" or "CQ DX CALL GRID"
    idx = (n > 2 && !looksLikeCall(words[1])) ? 2 : 1;
  }
  else if(n == 3 && isGrid4(words[1]) && isdigit(words[2][0]))
    idx = 0;                               // WSPR: CALL GRID dBm
  else
    idx = n >= 2 ? 1 : 0;                  // "TO FROM ...": the sender is second

  if(idx < n && looksLikeCall(words[idx]))
  {
    strncpy(call, words[idx], 12);
    call[12] = 0;
  }
  for(int i = n - 1; i > idx; i--)
  {
    char g4[5];
    strncpy(g4, words[i], 4);
    g4[4] = 0;
    size_t wl = strlen(words[i]);
    if((wl == 4 || (wl == 6 && isalpha(words[i][4]) && isalpha(words[i][5]))) && isGrid4(g4))
    {
      strncpy(grid, words[i], 6);
      grid[6] = 0;
      break;
    }
  }
}

static char locator[7] = "";
static bool locatorLoaded = false;

const char *myLocator()
{
  if(!locatorLoaded)
  {
    Preferences p;
    if(p.begin("goldenmini", true, STORAGE_PARTITION))
    {
      String s = p.getString("loc", "");
      strncpy(locator, s.c_str(), 6);
      locator[6] = 0;
      p.end();
    }
    locatorLoaded = true;
  }
  return locator;
}

void setMyLocator(const char *grid)
{
  char g[7];
  strncpy(g, grid, 6);
  g[6] = 0;
  for(char *c = g; *c; c++) *c = toupper(*c);
  float la, lo;
  if(*g && !gridToLatLon(g, &la, &lo)) return;
  strcpy(locator, g);
  locatorLoaded = true;
  Preferences p;
  if(p.begin("goldenmini", false, STORAGE_PARTITION))
  {
    p.putString("loc", locator);
    p.end();
  }
}
