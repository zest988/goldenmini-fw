// JS8 receive: candidate search, demodulation, LDPC (174,87) decoding,
// CRC-12 check and message unpacking. See js8.h.
//
// The candidate heap and waterfall access follow ft8_lib (MIT licence,
// Karlis Goba); everything JS8-specific is written from the protocol
// description.

#include "js8.h"
#include "js8_tables.h"
#include "js8_words.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

//
// Submodes
//
static const uint8_t kCostasOriginal[3][7] = { { 4, 2, 5, 6, 1, 3, 0 }, { 4, 2, 5, 6, 1, 3, 0 }, { 4, 2, 5, 6, 1, 3, 0 } };
static const uint8_t kCostasModified[3][7] = { { 0, 6, 2, 3, 5, 4, 1 }, { 1, 5, 0, 2, 3, 6, 4 }, { 2, 5, 0, 6, 4, 1, 3 } };

static const js8_submode_info_t kSubmodes[] = {
    { 1920 / 12000.0f, 15.0f, 0.5f, kCostasOriginal }, // NORMAL
    { 1200 / 12000.0f, 10.0f, 0.2f, kCostasModified }, // FAST
    { 600 / 12000.0f, 6.0f, 0.1f, kCostasModified },   // TURBO
    { 3840 / 12000.0f, 30.0f, 0.5f, kCostasModified }, // SLOW
};

const js8_submode_info_t* js8_submode(js8_submode_t mode)
{
    if ((int)mode < 0 || (int)mode > JS8_SLOW)
        mode = JS8_NORMAL;
    return &kSubmodes[mode];
}

//
// Waterfall access and candidate search
//
static const WF_ELEM_T* cand_mag(const ftx_waterfall_t* wf, const ftx_candidate_t* c)
{
    int offset = c->time_offset;
    offset = (offset * wf->time_osr) + c->time_sub;
    offset = (offset * wf->freq_osr) + c->freq_sub;
    offset = (offset * wf->num_bins) + c->freq_offset;
    return wf->mag + offset;
}

static int sync_score(const ftx_waterfall_t* wf, const ftx_candidate_t* c, const uint8_t costas[3][7])
{
    int score = 0, n = 0;
    const WF_ELEM_T* base = cand_mag(wf, c);
    for (int m = 0; m < 3; ++m)
    {
        for (int k = 0; k < 7; ++k)
        {
            int block = 36 * m + k;
            int abs_block = c->time_offset + block;
            if (abs_block < 0)
                continue;
            if (abs_block >= wf->num_blocks)
                break;
            const WF_ELEM_T* p = base + block * wf->block_stride;
            int sm = costas[m][k];
            // Expected tone against its neighbours in frequency and time
            if (sm > 0) { score += WF_ELEM_MAG_INT(p[sm]) - WF_ELEM_MAG_INT(p[sm - 1]); ++n; }
            if (sm < 7) { score += WF_ELEM_MAG_INT(p[sm]) - WF_ELEM_MAG_INT(p[sm + 1]); ++n; }
            if (k > 0 && abs_block > 0) { score += WF_ELEM_MAG_INT(p[sm]) - WF_ELEM_MAG_INT(p[sm - wf->block_stride]); ++n; }
            if (k + 1 < 7 && abs_block + 1 < wf->num_blocks) { score += WF_ELEM_MAG_INT(p[sm]) - WF_ELEM_MAG_INT(p[sm + wf->block_stride]); ++n; }
        }
    }
    return n ? score / n : 0;
}

static void heap_down(ftx_candidate_t h[], int n)
{
    int cur = 0;
    for (;;)
    {
        int l = 2 * cur + 1, r = l + 1, s = cur;
        if (l < n && h[l].score < h[s].score) s = l;
        if (r < n && h[r].score < h[s].score) s = r;
        if (s == cur) break;
        ftx_candidate_t t = h[s]; h[s] = h[cur]; h[cur] = t;
        cur = s;
    }
}

static void heap_up(ftx_candidate_t h[], int n)
{
    int cur = n - 1;
    while (cur > 0)
    {
        int p = (cur - 1) / 2;
        if (!(h[cur].score < h[p].score)) break;
        ftx_candidate_t t = h[p]; h[p] = h[cur]; h[cur] = t;
        cur = p;
    }
}

int js8_find_candidates(const ftx_waterfall_t* wf, const uint8_t costas[3][7], int num_candidates,
                        ftx_candidate_t heap[], int min_score)
{
    int size = 0;
    ftx_candidate_t c;
    // Allow the first or last sync block to fall outside the slot, as long as all data symbols are there
    int t_max = wf->num_blocks - 79 + 7;
    for (c.time_sub = 0; c.time_sub < wf->time_osr; ++c.time_sub)
        for (c.freq_sub = 0; c.freq_sub < wf->freq_osr; ++c.freq_sub)
            for (c.time_offset = -7; c.time_offset < t_max && c.time_offset < 30; ++c.time_offset)
                for (c.freq_offset = 0; c.freq_offset + 7 < wf->num_bins; ++c.freq_offset)
                {
                    c.score = sync_score(wf, &c, costas);
                    if (c.score < min_score) continue;
                    if (size == num_candidates && c.score > heap[0].score)
                    {
                        heap[0] = heap[--size];
                        heap_down(heap, size);
                    }
                    if (size < num_candidates)
                    {
                        heap[size++] = c;
                        heap_up(heap, size);
                    }
                }
    // Sort best first
    for (int n = size; n > 1; --n)
    {
        ftx_candidate_t t = heap[n - 1]; heap[n - 1] = heap[0]; heap[0] = t;
        heap_down(heap, n - 1);
    }
    return size;
}

//
// Soft bits. Tones carry 3 bits in natural binary order (no Gray code);
// the first 29 data symbols are the parity half of the codeword.
//
static float max4(float a, float b, float c, float d)
{
    float x = a > b ? a : b, y = c > d ? c : d;
    return x > y ? x : y;
}

static void extract_llr(const ftx_waterfall_t* wf, const ftx_candidate_t* cand, float llr[174])
{
    const WF_ELEM_T* base = cand_mag(wf, cand);
    for (int k = 0; k < 58; ++k)
    {
        int sym = k < 29 ? 7 + k : 14 + k;   // 7..35, 43..71
        int block = cand->time_offset + sym;
        float* out = llr + 3 * k;
        if (block < 0 || block >= wf->num_blocks)
        {
            out[0] = out[1] = out[2] = 0;
            continue;
        }
        const WF_ELEM_T* p = base + sym * wf->block_stride;
        float s[8];
        for (int j = 0; j < 8; ++j) s[j] = WF_ELEM_MAG(p[j]);
        out[0] = max4(s[4], s[5], s[6], s[7]) - max4(s[0], s[1], s[2], s[3]);
        out[1] = max4(s[2], s[3], s[6], s[7]) - max4(s[0], s[1], s[4], s[5]);
        out[2] = max4(s[1], s[3], s[5], s[7]) - max4(s[0], s[2], s[4], s[6]);
    }
    // Normalise the spread of the soft bits
    float sum = 0, sum2 = 0;
    for (int i = 0; i < 174; ++i) { sum += llr[i]; sum2 += llr[i] * llr[i]; }
    float var = (sum2 - sum * sum / 174) / 174;
    if (var <= 1e-9f) return;
    float f = sqrtf(24.0f / var);
    for (int i = 0; i < 174; ++i) llr[i] *= f;
}

//
// LDPC (174,87) belief propagation
//
static float tanh_fast(float x)
{
    if (x < -4.97f) return -1.0f;
    if (x > 4.97f) return 1.0f;
    float x2 = x * x;
    return x * (945.0f + x2 * (105.0f + x2)) / (945.0f + x2 * (420.0f + x2 * 15.0f));
}

static float atanh_fast(float x)
{
    float x2 = x * x;
    return x * (945.0f + x2 * (-735.0f + x2 * 64.0f)) / (945.0f + x2 * (-1050.0f + x2 * 225.0f));
}

static int parity_errors(const uint8_t cw[174])
{
    int bad = 0;
    for (int m = 0; m < 87; ++m)
    {
        int x = 0;
        for (int i = 1; i <= kJS8_Nm[m][0]; ++i) x ^= cw[kJS8_Nm[m][i]];
        bad += x;
    }
    return bad;
}

// Returns remaining parity errors (0 = valid codeword)
static int bp_decode(const float llr[174], int max_iters, uint8_t cw[174])
{
    static float tov[174][3];
    static float toc[87][7];
    float zn[174];
    memset(tov, 0, sizeof(tov));
    for (int m = 0; m < 87; ++m)
        for (int i = 0; i < kJS8_Nm[m][0]; ++i) toc[m][i] = llr[kJS8_Nm[m][i + 1]];

    int best = 87;
    for (int iter = 0; iter < max_iters; ++iter)
    {
        for (int n = 0; n < 174; ++n)
        {
            zn[n] = llr[n] + tov[n][0] + tov[n][1] + tov[n][2];
            cw[n] = zn[n] > 0 ? 1 : 0;
        }
        int bad = parity_errors(cw);
        if (bad == 0) return 0;
        if (bad < best) best = bad;

        // Bits to checks
        for (int m = 0; m < 87; ++m)
            for (int i = 0; i < kJS8_Nm[m][0]; ++i)
            {
                int n = kJS8_Nm[m][i + 1];
                float t = zn[n];
                for (int k = 0; k < 3; ++k)
                    if (kJS8_Mn[n][k] == m) t -= tov[n][k];
                toc[m][i] = tanh_fast(-t / 2);
            }
        // Checks to bits
        for (int n = 0; n < 174; ++n)
            for (int k = 0; k < 3; ++k)
            {
                int m = kJS8_Mn[n][k];
                float prod = 1.0f;
                for (int i = 0; i < kJS8_Nm[m][0]; ++i)
                    if (kJS8_Nm[m][i + 1] != n) prod *= toc[m][i];
                tov[n][k] = -2.0f * atanh_fast(prod);
            }
    }
    return best;
}

//
// CRC-12 (augmented, polynomial 0xC06, as Boost's augmented_crc) xor 42
//
uint16_t js8_crc12(const uint8_t bytes[11])
{
    uint16_t rem = 0;
    for (int i = 0; i < 11 * 8; ++i)
    {
        int bit = (bytes[i / 8] >> (7 - i % 8)) & 1;
        int top = (rem >> 11) & 1;
        rem = (uint16_t)(((rem << 1) | bit) & 0xFFF);
        if (top) rem ^= 0xC06;
    }
    return rem ^ 42;
}

static bool crc_ok(const uint8_t bits[87])
{
    uint8_t b[11] = { 0 };
    for (int i = 0; i < 87; ++i)
        if (bits[i]) b[i / 8] |= (uint8_t)(1 << (7 - i % 8));
    uint16_t rx = (uint16_t)(((b[9] & 0x1F) << 7) | (b[10] >> 1));
    b[9] &= 0xE0;
    b[10] = 0;
    return rx == js8_crc12(b);
}

bool js8_decode_candidate(const ftx_waterfall_t* wf, const ftx_candidate_t* cand, int max_iterations, js8_frame_t* frame)
{
    float llr[174];
    uint8_t cw[174];
    extract_llr(wf, cand, llr);
    if (bp_decode(llr, max_iterations, cw) != 0) return false;

    // An all-zero codeword passes every check; reject it
    int ones = 0;
    for (int i = 0; i < 174; ++i) ones += cw[i];
    if (!ones) return false;

    memcpy(frame->bits, cw + 87, 87);
    if (!crc_ok(frame->bits)) return false;
    frame->flags = (frame->bits[72] << 2) | (frame->bits[73] << 1) | frame->bits[74];
    int err = 0;
    for (int i = 0; i < 174; ++i)
        if ((cw[i] ? 1 : -1) * llr[i] < 0) ++err;
    frame->errors = err;
    return true;
}

//
// Encoder (used by the tests)
//
void js8_encode(const uint8_t payload[9], int frame_type, const uint8_t costas[3][7], uint8_t tones[79])
{
    uint8_t b[11] = { 0 };
    memcpy(b, payload, 9);
    b[9] = (uint8_t)((frame_type & 7) << 5);
    uint16_t crc = js8_crc12(b);
    b[9] |= (crc >> 7) & 0x1F;
    b[10] = (uint8_t)((crc & 0x7F) << 1);

    uint8_t msg[87], par[87];
    for (int i = 0; i < 87; ++i) msg[i] = (b[i / 8] >> (7 - i % 8)) & 1;
    for (int i = 0; i < 87; ++i)
    {
        int x = 0;
        for (int j = 0; j < 87; ++j)
            if ((kJS8_Gen[i][j / 8] >> (7 - j % 8)) & 1) x ^= msg[j];
        par[i] = (uint8_t)x;
    }
    for (int m = 0; m < 3; ++m) memcpy(tones + 36 * m, costas[m], 7);
    for (int k = 0; k < 29; ++k)
    {
        tones[7 + k] = (uint8_t)((par[3 * k] << 2) | (par[3 * k + 1] << 1) | par[3 * k + 2]);
        tones[43 + k] = (uint8_t)((msg[3 * k] << 2) | (msg[3 * k + 1] << 1) | msg[3 * k + 2]);
    }
}

//
// Message text
//
static const char kAlnum[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ /@";
static const uint32_t NBASECALL = 37u * 36u * 10u * 27u * 27u * 27u;
static const uint32_t NBASEGRID = 180u * 180u;
static const uint32_t NUSERGRID = 180u * 180u + 10u;
static const uint32_t NMAXGRID = (1u << 15) - 1u;

static const char* const kGroups[] = {
    "<....>", "@ALLCALL", "@JS8NET", "@DX/NA", "@DX/SA", "@DX/EU", "@DX/AS", "@DX/AF", "@DX/OC", "@DX/AN",
    "@REGION/1", "@REGION/2", "@REGION/3", "@GROUP/0", "@GROUP/1", "@GROUP/2", "@GROUP/3", "@GROUP/4",
    "@GROUP/5", "@GROUP/6", "@GROUP/7", "@GROUP/8", "@GROUP/9", "@COMMAND", "@CONTROL", "@NET", "@NTS",
    "@RESERVE/0", "@RESERVE/1", "@RESERVE/2", "@RESERVE/3", "@RESERVE/4", "@APRSIS", "@RAGCHEW", "@JS8",
    "@EMCOMM", "@ARES", "@MARS", "@AMRRON", "@RACES", "@RAYNET", "@RADAR", "@SKYWARN", "@CQ", "@HB", "@QSO",
    "@QSOPARTY", "@CONTEST", "@FIELDDAY", "@SOTA", "@IOTA", "@POTA", "@QRP", "@QRO",
};

// Directed command codes (first name JS8Call lists for each code)
static const char* const kCmds[32] = {
    " SNR?", " DIT DIT", " NACK", " HEARING?", " GRID?", ">", " STATUS?", " STATUS", " HEARING", " MSG",
    " MSG TO:", " QUERY", " QUERY MSGS", " QUERY CALL", " ACK", " GRID", " INFO?", " INFO", " FB", " HW CPY?",
    " SK", " RR", " QSL?", " QSL", " CMD", " SNR", " NO", " YES", " 73", " HEARTBEAT SNR", " AGN?", " ",
};

static const char* const kCqs[8] = { "CQ CQ CQ", "CQ DX", "CQ QRP", "CQ CONTEST", "CQ FIELD", "CQ FD", "CQ CQ", "CQ" };

static uint64_t bits_value(const uint8_t* b, int n)
{
    uint64_t v = 0;
    for (int i = 0; i < n; ++i) v = (v << 1) | (b[i] & 1);
    return v;
}

typedef struct { char* p; int left; } outbuf_t;

static void put(outbuf_t* o, const char* s)
{
    while (*s && o->left > 1) { *o->p++ = *s++; o->left--; }
    *o->p = 0;
}

static void put_trimmed(outbuf_t* o, const char* s, int n)
{
    // Skip spaces, as JS8Call removes them from packed callsigns
    for (int i = 0; i < n; ++i)
        if (s[i] != ' ' && o->left > 1) { *o->p++ = s[i]; o->left--; }
    *o->p = 0;
}

static void put_snr(outbuf_t* o, int snr)
{
    char t[8];
    if (snr < -60 || snr > 60) return;
    snprintf(t, sizeof(t), "%c%02d", snr >= 0 ? '+' : '-', snr >= 0 ? snr : -snr);
    put(o, t);
}

static void put_callsign(outbuf_t* o, uint32_t v, bool portable)
{
    if (v > NBASECALL && v - NBASECALL - 1 < sizeof(kGroups) / sizeof(kGroups[0]))
    {
        put(o, kGroups[v - NBASECALL - 1]);
        return;
    }
    char w[8];
    w[5] = kAlnum[v % 27 + 10]; v /= 27;
    w[4] = kAlnum[v % 27 + 10]; v /= 27;
    w[3] = kAlnum[v % 27 + 10]; v /= 27;
    w[2] = kAlnum[v % 10]; v /= 10;
    w[1] = kAlnum[v % 36]; v /= 36;
    w[0] = v < 39 ? kAlnum[v] : '?';
    w[6] = 0;
    char call[12];
    int n = 0;
    for (int i = 0; i < 6; ++i) if (w[i] != ' ') call[n++] = w[i];
    call[n] = 0;
    // Prefix workarounds used by the packer
    char fixed[16];
    if (!strncmp(call, "3D0", 3)) snprintf(fixed, sizeof(fixed), "3DA0%s", call + 3);
    else if (call[0] == 'Q' && call[1] >= 'A' && call[1] <= 'Z') snprintf(fixed, sizeof(fixed), "3X%s", call + 1);
    else snprintf(fixed, sizeof(fixed), "%s", call);
    put(o, fixed);
    if (portable) put(o, "/P");
}

static void put_alnum50(outbuf_t* o, uint64_t v)
{
    char w[11];
    w[10] = kAlnum[v % 38]; v /= 38;
    w[9] = kAlnum[v % 38]; v /= 38;
    w[8] = kAlnum[v % 38]; v /= 38;
    w[7] = (v % 2) ? '/' : ' '; v /= 2;
    w[6] = kAlnum[v % 38]; v /= 38;
    w[5] = kAlnum[v % 38]; v /= 38;
    w[4] = kAlnum[v % 38]; v /= 38;
    w[3] = (v % 2) ? '/' : ' '; v /= 2;
    w[2] = kAlnum[v % 38]; v /= 38;
    w[1] = kAlnum[v % 38]; v /= 38;
    w[0] = kAlnum[v % 39];
    put_trimmed(o, w, 11);
}

static void put_grid(outbuf_t* o, uint32_t value)
{
    if (value > NBASEGRID) return;
    float dlat = (float)(value % 180) - 90;
    float dlong = (float)(value / 180) * 2 - 180 + 2;
    int nlong = (int)(60.0f * (180.0f - dlong) / 5);
    int nlat = (int)(60.0f * (dlat + 90) / 2.5f);
    char g[5];
    g[0] = (char)('A' + nlong / 240);
    g[2] = (char)('0' + (nlong - 240 * (nlong / 240)) / 24);
    g[1] = (char)('A' + nlat / 240);
    g[3] = (char)('0' + (nlat - 240 * (nlat / 240)) / 24);
    g[4] = 0;
    put(o, g);
}

// Huffman table for uncompressed text data
static const struct { char c; const char* code; } kHuff[] = {
    { ' ', "01" }, { 'E', "100" }, { 'T', "1101" }, { 'A', "0011" }, { 'O', "11111" }, { 'I', "11100" },
    { 'N', "10111" }, { 'S', "10100" }, { 'H', "00011" }, { 'R', "00000" }, { 'D', "111011" }, { 'L', "110011" },
    { 'C', "110001" }, { 'U', "101101" }, { 'M', "101011" }, { 'W', "001011" }, { 'F', "001001" },
    { 'G', "000101" }, { 'Y', "000011" }, { 'P', "1111011" }, { 'B', "1111001" }, { '.', "1110100" },
    { 'V', "1100101" }, { 'K', "1100100" }, { '-', "1100001" }, { '+', "1100000" }, { '?', "1011001" },
    { '!', "1011000" }, { '"', "1010101" }, { 'X', "1010100" }, { '0', "0010101" }, { 'J', "0010100" },
    { '1', "0010001" }, { 'Q', "0010000" }, { '2', "0001001" }, { 'Z', "0001000" }, { '3', "0000101" },
    { '5', "0000100" }, { '4', "11110101" }, { '9', "11110100" }, { '8', "11110001" }, { '6', "11110000" },
    { '7', "11101011" }, { '/', "11101010" },
};

static void huff_decode(outbuf_t* o, const uint8_t* b, int n)
{
    int i = 0;
    while (i < n)
    {
        bool found = false;
        for (unsigned k = 0; k < sizeof(kHuff) / sizeof(kHuff[0]) && !found; ++k)
        {
            const char* code = kHuff[k].code;
            int len = (int)strlen(code);
            if (i + len > n) continue;
            int j = 0;
            while (j < len && (b[i + j] ? '1' : '0') == code[j]) ++j;
            if (j == len)
            {
                char t[2] = { kHuff[k].c, 0 };
                put(o, t);
                i += len;
                found = true;
            }
        }
        if (!found) break;
    }
}

// Dictionary word by index: an index of every 64th word, then a short scan
static const char* dict_word(uint32_t index)
{
    static uint32_t starts[JS8_WORD_COUNT / 64];
    static bool ready = false;
    if (index >= JS8_WORD_COUNT) return 0;
    if (!ready)
    {
        uint32_t pos = 0;
        for (uint32_t w = 0; w < JS8_WORD_COUNT; ++w)
        {
            if (w % 64 == 0) starts[w / 64] = pos;
            while (kJS8_Words[pos]) ++pos;
            ++pos;
        }
        ready = true;
    }
    uint32_t pos = starts[index / 64];
    for (uint32_t k = index % 64; k; --k)
    {
        while (kJS8_Words[pos]) ++pos;
        ++pos;
    }
    return &kJS8_Words[pos];
}

// (s,c)-dense coded words with 4-bit nibbles, s = 7, c = 9
static void jsc_decode(outbuf_t* o, const uint8_t* b, int n)
{
    enum { S = 7, C = 9, MAXN = 24 };
    uint32_t base[8];
    base[0] = 0;
    uint32_t sc = S;
    for (int k = 1; k < 8; ++k) { base[k] = base[k - 1] + sc; sc *= C; }

    uint8_t nib[MAXN];
    int sep[MAXN];
    int nn = 0, ns = 0, i = 0;
    while (i < n && nn < MAXN)
    {
        if (n - i < 4) break;
        uint8_t v = (uint8_t)bits_value(b + i, 4);
        nib[nn++] = v;
        i += 4;
        if (v < S)
        {
            if (n - i > 0 && b[i]) sep[ns++] = nn - 1;
            i += 1;
        }
    }
    int start = 0, si = 0;
    while (start < nn)
    {
        int k = 0;
        uint32_t j = 0;
        while (start + k < nn && nib[start + k] >= S)
        {
            j = j * C + (nib[start + k] - S);
            ++k;
        }
        if (j >= 262144u || start + k >= nn) break;
        j = j * S + nib[start + k] + base[k];
        if (j >= 262144u) break;
        const char* w = dict_word(j);
        put(o, w ? w : "<?>");
        if (si < ns && sep[si] == start + k)
        {
            put(o, " ");
            ++si;
        }
        start += k + 1;
    }
}

int js8_frame_text(const js8_frame_t* f, char* out, int max)
{
    outbuf_t o = { out, max };
    if (max > 0) out[0] = 0;
    const uint8_t* b = f->bits;   // 72 payload bits
    uint8_t rem = (uint8_t)bits_value(b + 64, 8);

    // Fast data: whole frame is dictionary-coded text, trailing 0 then padding
    if (f->flags & JS8_FLAG_DATA)
    {
        int last0 = -1;
        for (int i = 0; i < 72; ++i) if (!b[i]) last0 = i;
        if (last0 <= 0) return 0;
        jsc_decode(&o, b, last0);
        return 'T';
    }

    // Data frame: [1][compressed][text][0][1...]
    if (b[0])
    {
        const uint8_t* d = b + 1;
        int last0 = -1;
        for (int i = 0; i < 71; ++i) if (!d[i]) last0 = i;
        if (last0 <= 1) return 0;
        if (d[0]) jsc_decode(&o, d + 1, last0 - 1);
        else huff_decode(&o, d + 1, last0 - 1);
        return 'T';
    }

    int type = (int)bits_value(b, 3);
    if (type == 3)
    {
        // Directed: [3][from 28][to 28][cmd 5] + [portable from][portable to][num 6]
        uint32_t from = (uint32_t)bits_value(b + 3, 28), to = (uint32_t)bits_value(b + 31, 28);
        int cmd = (int)bits_value(b + 59, 5) % 32;
        int num = rem % 64;
        put_callsign(&o, from, (rem >> 7) & 1);
        put(&o, ": ");
        put_callsign(&o, to, (rem >> 6) & 1);
        put(&o, kCmds[cmd]);
        if (num)
        {
            put(&o, " ");
            if (cmd == 25 || cmd == 29) put_snr(&o, num - 31);
            else { char t[8]; snprintf(t, sizeof(t), "%d", num - 31); put(&o, t); }
        }
        return 'D';
    }

    // Heartbeat / compound: [3][callsign 50][11] + [5][3]
    uint64_t call = bits_value(b + 3, 50);
    uint32_t num = (uint32_t)((bits_value(b + 53, 11) << 5) | (rem >> 3));
    int bits3 = rem & 7;
    put_alnum50(&o, call);
    if (type == 0)
    {
        put(&o, ": ");
        if (num & (1u << 15)) { put(&o, "@ALLCALL "); put(&o, kCqs[bits3]); }
        else put(&o, "@HB HEARTBEAT");
        if ((num & 0x7FFF) <= NBASEGRID) { put(&o, " "); put_grid(&o, num & 0x7FFF); }
        return 'H';
    }
    if (type == 1 || type == 2)
    {
        if (type == 1) put(&o, ":");
        if (num <= NBASEGRID) { put(&o, " "); put_grid(&o, num); }
        else if (num >= NUSERGRID && num < NMAXGRID)
        {
            uint32_t v = num - NUSERGRID;
            if (v & 0x80)
            {
                put(&o, (v & 0x40) ? " HEARTBEAT SNR " : " SNR ");
                put_snr(&o, (int)(v & 0x3F) - 31);
            }
            else put(&o, kCmds[v & 0x1F]);
        }
        return 'C';
    }
    return 0;
}
