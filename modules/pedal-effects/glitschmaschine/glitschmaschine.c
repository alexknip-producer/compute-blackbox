// SPDX-License-Identifier: GPL-3.0-only
// Loop-point and wrapping read-phase design adapted from Emilie Gillet's
// Clouds LoopingSamplePlayer (2014, MIT). See LICENSES/Clouds-MIT.txt.
#include "llfx.h"

enum { MODE, LATCH, SYNC, GRAIN, FRAME, RANDOM, SHAPE, DENSITY,
       DEGRADE, DESTROY, CHAOS, MUTE, MIX, VOLUME };
// Native-rate stereo block truncation coding for the two longer rings.
// A 16-frame window stores one decision bit per frame and two stereo levels.
// A 256-frame window stores sixteen decision words and two stereo levels.
enum { NEAR = 12000, MID = 48000, FAR = 576000, PAGE = 16 };
enum { MID_WORDS = (MID / 16 + 1)*3, FAR_WORDS = (FAR / 256 + 1)*18,
       MID_BANK = NEAR*2, FAR_BANK = MID_BANK + MID_WORDS,
       SAVED_WORDS = (FAR_WORDS + PAGE-1) / PAGE * PAGE,
       GROUPS = (SAVED_WORDS/PAGE + 31)/32, ROOTS = (GROUPS+31)/32 };
#define INLINE static inline __attribute__((always_inline))

typedef struct { int l[2], r[2]; unsigned high; } Levels;
typedef struct {
    // Padding lets the last copy-on-write page extend past the valid words.
    int16_t live[FAR_BANK + SAVED_WORDS], frozen[SAVED_WORDS];
    uint32_t root[ROOTS], pages[GROUPS];
    unsigned head[3], tier, anchor, active, binding;
    unsigned count, length, origin, span, phase, skipped;
    int speed;
    uint8_t presses[2];
    uint32_t rng;
    int center[2], held[2];
    Levels small, large;
    unsigned decisions, lane;
    unsigned hold, frame_left, shape;
    float grain_error, frame_error, frame_period, shape_gain;
} Machine;
_Static_assert(LLFX_SAMPLE_RATE == 48000, "requires 48 kHz");
_Static_assert(sizeof(Machine) <= 228608, "LLFX state too small");

INLINE unsigned cells(unsigned tier) { return tier == 0 ? NEAR : tier == 1 ? MID+16 : FAR+256; }
INLINE unsigned bank(unsigned tier) { return tier == 0 ? 0 : tier == 1 ? MID_BANK : FAR_BANK; }

INLINE unsigned noise(Machine *s)
{
    // Use high bits of the LCG, including for probability decisions.
    s->rng = s->rng * 1664525u + 1013904223u;
    return s->rng >> 16;
}

INLINE float period(unsigned index, unsigned bpm, unsigned frame)
{
    if (!bpm) {
        unsigned samples = index < 2 ? 6u << index :
            (index & 1 ? 36u : 24u) << ((index - 2) / 2);
        return (float)(samples << (frame ? 3 : 0));
    }
    // One whole note is 768 ticks. The choices are in increasing duration.
    unsigned octave = index / 3;
    unsigned ticks = index == 23 ? 1152 : index == 0 ? 4 :
        index % 3 == 0 ? 9u << (octave - 1) :
        (index % 3 == 1 ? 6u : 8u) << octave;
    return (15000.f * ticks) / bpm;
}

INLINE unsigned next_length(float samples, float *error)
{
    unsigned n = (unsigned)samples;
    *error += samples - n;
    if (*error >= 1.f) { *error -= 1.f; ++n; }
    return n;
}

INLINE unsigned radius(unsigned amount) { return (amount * 23 + 99) / 100; }

INLINE unsigned random_grain(Machine *s, const uint8_t *p)
{
    unsigned i = p[GRAIN], amount = p[RANDOM];
    if (!amount || noise(s) * 100u >= (amount << 16)) return i;
    unsigned r = radius(amount);
    unsigned lo = i > r ? i-r : 0, hi = i+r < 23 ? i+r : 23;
    // Draw from the neighbours, excluding the unchanged choice.
    unsigned pick = lo + ((noise(s) * (hi-lo)) >> 16);
    return pick + (pick >= i);
}

// Longer history uses an 8-bit sign/exponent/mantissa per lane. The recent
// ring keeps signed PCM16. No codec, hold or filtering touches the dry lane.
INLINE unsigned pack8(int pcm)
{
    unsigned mag = pcm < 0 ? (unsigned)(-pcm) : (unsigned)pcm;
    unsigned biased = (mag >> 10) + 32;
    unsigned exp = 26u - __builtin_clz(biased);
    if (exp > 7) exp = 7;
    unsigned mant = (biased >> (exp + 1)) - 16;
    if (mant > 15) mant = 15;
    return (pcm < 0 ? 128u : 0u) | (exp << 4) | mant;
}

INLINE int unpack8(unsigned code)
{
    unsigned exp = (code >> 4) & 7;
    // Scale the eight exponent bands to the complete 24-bit input range.
    int v = (int)((((code & 15) + 16) << (exp + 1)) - 32) * 1024;
    return code & 128 ? -v : v;
}

INLINE unsigned packed(int l, int r) { return pack8(l) | (pack8(r) << 8); }

INLINE unsigned saved(const Machine *s, unsigned word)
{
    unsigned page = word / PAGE, group = page / 32;
    return (s->root[group / 32] & (1u << (group % 32))) &&
           (s->pages[group] & (1u << (page % 32)));
}

INLINE void preserve(Machine *s, unsigned word)
{
    if (saved(s, word)) return;
    unsigned page = word / PAGE, group = page / 32, flag = 1u << (group % 32);
    if (!(s->root[group / 32] & flag)) {
        s->root[group / 32] |= flag;
        s->pages[group] = 0;
    }
    s->pages[group] |= 1u << (page % 32);
    unsigned first = page * PAGE;
    const int16_t *src = s->live + bank(s->tier) + first;
    for (unsigned i = 0; i < PAGE; ++i) s->frozen[first+i] = src[i];
}

INLINE void store_live(Machine *s, unsigned tier, unsigned word, int16_t value)
{
    if (s->active && tier == s->tier) preserve(s,word);
    s->live[bank(tier)+word] = value;
}

INLINE unsigned centroid(const Levels *a, const Levels *b, unsigned bit, unsigned frames)
{
    int l = a->l[bit], r = a->r[bit];
    unsigned high = a->high;
    if (b) { l += b->l[bit]; r += b->r[bit]; high += b->high; }
    unsigned n = bit ? high : frames-high;
    return n ? packed(l/(int)n, r/(int)n) : 0;
}

INLINE void clear_levels(Levels *v)
{
    v->high = 0;
    for (unsigned j=0; j<2; ++j) v->l[j] = v->r[j] = 0;
}

INLINE void record(Machine *s, int l, int r)
{
    unsigned pos = s->head[0], word = pos*2;
    if (s->active && !s->tier) preserve(s,word);
    s->live[word] = l >> 8;
    s->live[word+1] = r >> 8;
    s->head[0] = pos+1 == NEAR ? 0 : pos+1;

    // A shared decision map retains transients at their original sample
    // positions. Both reconstruction vectors carry independent L/R values.
    int dl = l-s->center[0], dr = r-s->center[1];
    s->center[0] += dl >> 5;
    s->center[1] += dr >> 5;
    int al = __builtin_abs(dl), ar = __builtin_abs(dr);
    if (al > 2*ar) s->lane = 0;
    if (ar > 2*al) s->lane = 1;
    unsigned bit = (s->lane ? dr : dl) >= 0;
    unsigned m = s->head[1], f = s->head[2];
    s->decisions |= bit << (m & 15);
    s->small.l[bit] += l; s->small.r[bit] += r; s->small.high += bit;
    if ((m & 15) == 15) {
        unsigned mid = (m >> 4)*3, far = (f >> 8)*18;
        store_live(s,1,mid,s->decisions);
        store_live(s,1,mid+1,centroid(&s->small,0,0,16));
        store_live(s,1,mid+2,centroid(&s->small,0,1,16));
        store_live(s,2,far+((f >> 4) & 15),s->decisions);
        for (unsigned j=0; j<2; ++j) {
            s->large.l[j] += s->small.l[j];
            s->large.r[j] += s->small.r[j];
        }
        s->large.high += s->small.high;
        clear_levels(&s->small);
        s->decisions = 0;
        if ((f & 255) == 255) {
            store_live(s,2,far+16,centroid(&s->large,0,0,256));
            store_live(s,2,far+17,centroid(&s->large,0,1,256));
            clear_levels(&s->large);
        }
    }
    s->head[1] = m+1 == MID+16 ? 0 : m+1;
    s->head[2] = f+1 == FAR+256 ? 0 : f+1;
}

INLINE void store_frozen(Machine *s, unsigned word, int value)
{
    preserve(s,word);
    s->frozen[word] = value;
}

INLINE int load_frozen(const Machine *s, unsigned word)
{
    return (saved(s,word) ? s->frozen : s->live + bank(s->tier))[word];
}

INLINE void seal_partial(Machine *s)
{
    // The last block can end at any sample. Seal only its partial decision
    // word and levels; the live encoder continues collecting the next input.
    unsigned mid = s->tier == 1, n = s->anchor & (mid ? 15 : 255);
    if (!n) return;
    unsigned base = mid ? (s->anchor >> 4)*3 : (s->anchor >> 8)*18;
    unsigned level = base + (mid ? 1 : 16);
    const Levels *prior = mid ? 0 : &s->large;
    if (n & 15) store_frozen(s,base+(n >> 4),s->decisions);
    store_frozen(s,level,centroid(&s->small,prior,0,n));
    store_frozen(s,level+1,centroid(&s->small,prior,1,n));
}

INLINE void set_shape(Machine *s, unsigned shape)
{
    s->shape = shape;
    if (shape) s->shape_gain = 200.f / (shape * (float)(s->length-1));
}

INLINE void repeat(Machine *s, const uint8_t *p, unsigned bpm)
{
    s->length = next_length(period(random_grain(s,p), bpm, 0), &s->grain_error);
    set_shape(s,p[SHAPE]);
    unsigned capacity = cells(s->tier);
    unsigned available = s->tier == 0 ? NEAR : s->tier == 1 ? MID : FAR;
    unsigned needed = s->length < available ? s->length : available;
    s->origin = s->anchor + capacity - needed;
    if (s->origin >= capacity) s->origin -= capacity;
    // Wall clock and read phase are independent, including on skips/reverse.
    s->span = 2 * needed;
    s->speed = 2;
    s->phase = s->skipped = s->count = 0;
    if (p[CHAOS] && noise(s)*100u < ((unsigned)p[CHAOS] << 16)) {
        unsigned bits = noise(s);
        int speed = (bits & 4) ? ((bits & 8) ? 1 : 4) : 2;
        s->speed = (bits & 1) ? -speed : speed;
        s->phase = (bits & 2) ? (unsigned)((noise(s) * (1.f/65536.f)) * s->span) :
                   s->speed < 0 ? s->span-2 : 0;
        s->skipped = (bits & 0x70) == 0;
    }
}

INLINE void capture(Machine *s, const uint8_t *p, unsigned bpm)
{
    unsigned hi = p[GRAIN] + radius(p[RANDOM]);
    float longest = period(hi > 23 ? 23 : hi, bpm, 0);
    s->tier = longest <= NEAR ? 0 : longest <= MID ? 1 : 2;
    s->anchor = s->head[s->tier];
    for (unsigned i = 0; i < ROOTS; ++i) s->root[i] = 0;
    s->active = 1;
    if (s->tier) seal_partial(s);
    s->grain_error = .5f;
    s->count = s->length;  // Start a new repeat at the next output sample.
}

INLINE int erode(int value, unsigned destroy)
{
    // Requantize and feed the loss back into the snapshot on every pass.
    unsigned mag = value < 0 ? -value : value;
    unsigned loss = ((mag >> 8) * destroy) + (1u << (4 + destroy/10));
    if (loss >= mag) return 0;
    mag = (mag-loss) & ~((1u << (8 + destroy/12))-1);
    return value < 0 ? -(int)mag : (int)mag;
}

INLINE void playback(Machine *s, const uint8_t *p, int wet[2])
{
    unsigned tier = s->tier, capacity = cells(tier);
    unsigned pos = s->origin + (s->phase >> 1);
    if (pos >= capacity) pos -= capacity;
    int next = (int)s->phase + s->speed;
    int l, r;
    if (!tier) {
        unsigned word = pos*2;
        const int16_t *src = (saved(s,word) ? s->frozen : s->live) + word;
        l = src[0]*256; r = src[1]*256;
        if (p[DESTROY] && ((next >> 1) != (int)(s->phase >> 1) || s->count+1 == s->length)) {
            preserve(s,word);
            s->frozen[word] = erode(l,p[DESTROY]) >> 8;
            s->frozen[word+1] = erode(r,p[DESTROY]) >> 8;
        }
    } else {
        unsigned mid = tier == 1, mask = mid ? 15 : 255;
        unsigned base = mid ? (pos >> 4)*3 : (pos >> 8)*18;
        unsigned map = base + ((pos & mask) >> 4);
        unsigned bit = ((uint16_t)load_frozen(s,map) >> (pos & 15)) & 1;
        unsigned level = base + (mid ? 1 : 16);
        unsigned pair = (uint16_t)load_frozen(s,level+bit);
        l = unpack8(pair & 255); r = unpack8(pair >> 8);
        // Erode the two reconstruction levels once per visited block, after
        // its last sample, so a normal pass remains intact until it repeats.
        int step = (next >> 1) - (int)(s->phase >> 1);
        if (p[DESTROY] && ((unsigned)((int)(pos & mask)+step) > mask || s->count+1 == s->length)) {
            for (unsigned j=0; j<2; ++j) {
                unsigned v = (uint16_t)load_frozen(s,level+j);
                store_frozen(s,level+j,packed(erode(unpack8(v & 255),p[DESTROY]),
                                              erode(unpack8(v >> 8),p[DESTROY])));
            }
        }
    }
    if (next < 0) next += s->span;
    if (next >= (int)s->span) next -= s->span;
    s->phase = (unsigned)next;
    if (s->skipped) { wet[0] = wet[1] = 0; return; }
    if (p[SHAPE]) {
        unsigned remaining = s->length-1-s->count;
        unsigned edge = remaining < s->count ? remaining : s->count;
        float gain = edge * s->shape_gain;
        if (gain < 1.f) {
            gain *= gain*(3.f-2.f*gain);
            l = (int)(l*gain); r = (int)(r*gain);
        }
    }
    wet[0] = l; wet[1] = r;
}

void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    Machine *s = state;
    unsigned bpm = p[SYNC] ? llfx_master_bpm(p) : 0;
    unsigned binding = p[LATCH] ? 1 + p[LATCH]*2 + p[MODE] : 1;
    unsigned foot = p[LATCH] == 1 ? LLFX_FOOT_DOWN : LLFX_FOOT_UP;
    uint8_t presses = llfx_foot_presses(p,foot);
    unsigned changed = binding != s->binding;
    unsigned rebound = changed && s->binding;
    unsigned events = (uint8_t)(presses-s->presses[foot]);
    if (changed) {
        s->active = s->frame_left = 0;
        s->frame_period = 0.f;
        s->binding = binding;
    }
    unsigned trigger = 0;
    if (p[LATCH]) {
        unsigned on = p[MODE] ? s->active ^ (events & 1u) :
                                llfx_foot_held(p,foot);
        if (rebound && p[MODE]) on = 0;
        trigger = on && (!s->active || events);
        if (!on) s->active = 0;
    } else {
        float frame = period(p[FRAME],bpm,1);
        if (frame != s->frame_period) {
            // Keep the elapsed fraction when tempo or Frame changes mid-frame.
            s->frame_error = .5f;
            s->frame_left = s->frame_period ?
                (unsigned)(s->frame_left * (frame/s->frame_period) + .5f) : next_length(frame,&s->frame_error);
            s->frame_period = frame;
        }
    }
    s->presses[0] = llfx_foot_presses(p,0);
    s->presses[1] = llfx_foot_presses(p,1);
    if (s->active && s->shape != p[SHAPE]) set_shape(s,p[SHAPE]);
    float wet_gain = p[MIX]*.01f, volume = p[VOLUME]*.01f;
    unsigned hold_length = 1 + p[DEGRADE]*p[DEGRADE]/300;
    unsigned crush = (p[DEGRADE]*21 + 99)/100;
    int mask = -(int)(1u << crush);
    for (unsigned i = 0; i < frames; ++i, pcm += 2) {
        if (!p[LATCH]) {
            if (!s->frame_left) {
                s->frame_left = next_length(s->frame_period,&s->frame_error);
                if (p[DENSITY] && noise(s)*100u < ((unsigned)p[DENSITY] << 16))
                    trigger = 1;
                else s->active = 0;
            }
            --s->frame_left;
        }
        if (trigger) {
            capture(s,p,bpm);
            trigger = 0;
        }
        int wet[2] = {pcm[0],pcm[1]};
        if (s->active) {
            if (s->count == s->length) repeat(s,p,bpm);
            playback(s,p,wet);
            ++s->count;
        }
        record(s,pcm[0],pcm[1]);
        if (p[DEGRADE]) {
            if (!s->hold || s->hold > hold_length) {
                s->held[0] = wet[0] & mask; s->held[1] = wet[1] & mask;
                s->hold = hold_length;
            }
            --s->hold; wet[0] = s->held[0]; wet[1] = s->held[1];
        } else s->hold = 0;
        unsigned muted = s->active && p[LATCH] && p[MODE] && p[MUTE];
        for (unsigned ch = 0; ch < 2; ++ch) {
            float out = volume * (muted ? wet_gain*wet[ch] : pcm[ch] + wet_gain*(wet[ch]-pcm[ch]));
            pcm[ch] = out >= 8388607.f ? 8388607 : out <= -8388608.f ? -8388608 : (int)out;
        }
    }
}
