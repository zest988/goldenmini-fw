#ifndef TEXT_DECODERS_H
#define TEXT_DECODERS_H

#include <stdint.h>
#include <stddef.h>

// Streaming text decoders for CW, RTTY, PSK31 and NAVTEX (SITOR-B).
// Pure C++ DSP so the same code runs on the radio and in host tests.
enum TextMode { TXT_OFF = 0, TXT_CW, TXT_RTTY, TXT_PSK31, TXT_NAVTEX };

class TextDecoder
{
public:
  typedef void (*Emit)(char c, void *ctx);
  virtual ~TextDecoder() {}
  virtual void process(const int16_t *x, size_t n) = 0;
  // Short status such as "18 WPM  650 Hz"
  virtual void info(char *buf, size_t len) const = 0;
  void onChar(Emit e, void *ctx) { emit = e; emitCtx = ctx; }
protected:
  void put(char c) { if(emit) emit(c, emitCtx); }
  Emit emit = nullptr;
  void *emitCtx = nullptr;
};

// Creates a decoder for 12 kHz audio. Caller deletes it.
TextDecoder *textDecoderCreate(int mode, int sampleRate);

#endif
