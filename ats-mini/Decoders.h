#ifndef DECODERS_H
#define DECODERS_H

#include <Arduino.h>

// Digital mode decoders that run on the radio from the GPIO11 audio:
// FT8 and FT4 (ft8_lib), and WSPR.
enum DecoderMode { DEC_OFF = 0, DEC_FT8, DEC_FT4, DEC_WSPR, DEC_CW, DEC_RTTY, DEC_PSK31, DEC_NAVTEX, DEC_SSTV, DEC_WEFAX, DEC_JS8 };
// Streaming modes (no UTC slots): text decoders and SSTV
// Continuous decoders (CW..WEFAX); FT8/FT4/WSPR/JS8 decode in time slots
static inline bool decoderIsText(int m) { return m >= DEC_CW && m != DEC_JS8; }
// Decoders whose output is shown as running text (JS8 included)
static inline bool decoderShowsText(int m) { return decoderIsText(m) || m == DEC_JS8; }

// Main loop only.
void decoderSetMode(const char *name);   // off, ft8, ft4, wspr, cw, rtty, psk31, navtex
bool decoderTick();                      // publishes results; returns redraw
const char *decoderStatusJson();         // small JSON object for the status message
int decoderMode();

// JSON array with the most recent decodes, newest last.
String decoderHistoryJson();

// Recent decodes for the radio's own screen
struct DecodeRow
{
  char ts[7];        // hhmmss UTC of the slot
  uint8_t mode;      // DEC_FT8 / DEC_FT4 / DEC_WSPR
  int8_t snr;
  uint16_t df;       // audio Hz
  char msg[36];
};
int decoderRows(DecodeRow *out, int max);   // newest first
uint32_t decoderSeq();                       // changes when rows or slot state change
int decoderProgress();                       // 0..100 of the current slot
int decoderLastCount();                      // decodes in the last slot, -1 if none yet
bool decoderBusy();

// Text modes: the most recent received text (up to max-1 chars) and a status line
size_t decoderText(char *out, size_t max);

// Long decode log for export and the map (PSRAM, oldest first)
struct LogEntry
{
  uint32_t epoch;    // UTC seconds of the slot start
  uint32_t freq;     // RF frequency of the signal, Hz
  int16_t dt10;      // time offset, 0.1 s
  uint16_t df;       // audio frequency, Hz
  int8_t snr;
  uint8_t mode;
  char msg[36];
};
size_t decoderLogCount();
bool decoderLogGet(size_t i, LogEntry &e);
void decoderLogClear();

// Text decoder log (all received text with a header line per session)
size_t decoderTextLogSize();
size_t decoderTextLogRead(size_t offset, char *out, size_t max);

// SSTV pictures kept in PSRAM (newest first, index 0)
static constexpr int SSTV_W = 320, SSTV_H = 256, SSTV_SLOTS = 6;
int sstvImageCount();
bool sstvImageGet(int i, const uint16_t **pixels, char *info, size_t infoLen, int *lines);
bool sstvReceiving();
void sstvStatus(char *out, size_t max);

// WEFAX chart being received (640 px wide, grey)
static constexpr int FAX_W = 640, FAX_MAX_LINES = 1400;
bool faxImage(const uint8_t **pixels, int *lines);
int faxState();                 // 0 idle, 1 phasing, 2 image, 3 stopped
bool faxAuto();
int faxLpm();
enum FaxRequest { FAX_START = 1, FAX_STOP, FAX_AUTO_ON, FAX_AUTO_OFF, FAX_LPM };
void faxRequest(int req, int arg = 0);
void decoderTextInfo(char *out, size_t max);

#endif
