// JS8 (JS8Call) receive support built on the ft8_lib waterfall.
//
// JS8 frames are 79 8-FSK symbols: three 7-symbol Costas sync blocks at
// symbols 0, 36 and 72, 29 parity symbols, then 29 message symbols. The
// 87-bit message (72 payload bits, 3 frame-type bits, CRC-12) is protected
// by an LDPC (174,87) code. This is an independent implementation from the
// published protocol; it reuses the MIT-licensed ft8_lib waterfall.
#ifndef JS8_H
#define JS8_H

#include <stdbool.h>
#include <stdint.h>
#include "../ft8/decode.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    JS8_NORMAL = 0,   // 15 s, 6.25 Hz tones
    JS8_FAST,         // 10 s, 10 Hz
    JS8_TURBO,        //  6 s, 20 Hz
    JS8_SLOW,         // 30 s, 3.125 Hz
} js8_submode_t;

typedef struct
{
    float symbol_period;   // seconds
    float slot_time;       // seconds
    float start_delay;     // seconds from slot start to the first symbol
    const uint8_t (*costas)[7];
} js8_submode_info_t;

const js8_submode_info_t* js8_submode(js8_submode_t mode);

// Frame flags carried in the 3 frame-type bits
#define JS8_FLAG_FIRST 1
#define JS8_FLAG_LAST  2
#define JS8_FLAG_DATA  4

typedef struct
{
    uint8_t bits[87];   // decoded message bits, 0/1
    int flags;          // JS8_FLAG_*
    int errors;         // hard errors corrected
} js8_frame_t;

// Candidate search over a waterfall made with the submode's symbol period
int js8_find_candidates(const ftx_waterfall_t* wf, const uint8_t costas[3][7], int num_candidates,
                        ftx_candidate_t heap[], int min_score);

// Demodulate and LDPC-decode one candidate; true when the CRC checks out
bool js8_decode_candidate(const ftx_waterfall_t* wf, const ftx_candidate_t* cand, int max_iterations,
                          js8_frame_t* frame);

// Turn a decoded frame into text as JS8Call shows it. Returns the kind:
// 'H' heartbeat/CQ, 'C' compound, 'D' directed, 'T' text data, 0 when not understood.
int js8_frame_text(const js8_frame_t* frame, char* out, int max);

// Testing helpers: build the 87 message bits / 79 tones of a frame
uint16_t js8_crc12(const uint8_t bytes[11]);
void js8_encode(const uint8_t payload[9], int frame_type, const uint8_t costas[3][7], uint8_t tones[79]);

#ifdef __cplusplus
}
#endif

#endif
