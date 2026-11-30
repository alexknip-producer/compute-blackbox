// SPDX-License-Identifier: GPL-3.0-only
// Loop-point and wrapping read-phase design adapted from Emilie Gillet's
// Clouds LoopingSamplePlayer (2014, MIT). See LICENSES/Clouds-MIT.txt.
#include "llfx.h"

enum { MODE, LATCH, SYNC, GRAIN, FRAME, RANDOM, SHAPE, DENSITY,
       DEGRADE, DESTROY, CHAOS, MUTE, MIX, VOLUME };
// One snapshot covers all 12 seconds. Resolution depends only on the age of
// the input sample at capture. Ring guards hold the neighbouring interpolation
// points even at the longest division. Each group of eight points uses one
// flag word and eight packed stereo words.
enum { NEAR = 2560, MID = 38400, FAR = 576000, PAGE = 16,
       MID_POINTS = MID/4+8, FAR_POINTS = FAR/16+8,
       MID_BANK = NEAR*2, FAR_BANK = MID_BANK + MID_POINTS/8*9,
       WORDS = (FAR_BANK + FAR_POINTS/8*9 + PAGE-1)/PAGE*PAGE,
       GROUPS = (WORDS/PAGE + 31)/32, ROOTS = (GROUPS+31)/32 };
#define INLINE static inline __attribute__((always_inline))

typedef struct { int sum, alternating, magnitude; } Band;
typedef struct { unsigned key; float coeff[2][5]; } Cell;
typedef struct {
    int16_t live[WORDS], frozen[WORDS];
    uint32_t root[ROOTS], pages[GROUPS];
    unsigned head[3], anchor[3], active, binding;
    unsigned count, length, span, phase, skipped;
    int speed;
    uint8_t presses[2];
    uint32_t grain_rng, chaos_rng, density_rng;
    Band group4[2], group16[2];
    Cell cache[2];
    int held[2];
    unsigned hold, frame_left, shape;
    float grain_error, frame_error, frame_period, shape_gain;
} Machine;
_Static_assert(LLFX_SAMPLE_RATE == 48000, "requires 48 kHz");
_Static_assert(sizeof(Machine) <= 228608, "LLFX state too small");

INLINE unsigned noise(uint32_t *state)
{
    *state = *state * 1664525u + 1013904223u;
    return *state >> 16;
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
    if (!amount || noise(&s->grain_rng) * 100u >= (amount << 16)) return i;
    unsigned r = radius(amount);
    unsigned lo = i > r ? i-r : 0, hi = i+r < 23 ? i+r : 23;
    // Draw from the neighbours, excluding the unchanged choice.
    unsigned pick = lo + ((noise(&s->grain_rng) * (hi-lo)) >> 16);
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
    unsigned rounded = (biased + (1u << exp)) >> (exp + 1);
    if (rounded == 32 && exp < 7) { ++exp; rounded = 16; }
    unsigned mant = rounded - 16;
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
    const int16_t *src = s->live + first;
    for (unsigned i = 0; i < PAGE; ++i) s->frozen[first+i] = src[i];
}

INLINE void store_live(Machine *s, unsigned word, int value)
{
    if (s->active) preserve(s,word);
    s->live[word] = value;
}

INLINE int load_frozen(const Machine *s, unsigned word)
{
    return (saved(s,word) ? s->frozen : s->live)[word];
}

// The cell average describes baseband audio. For a predominantly alternating
// input use its signed alternating average instead, retaining native polarity
// on reconstruction. Choose independently for each channel.
INLINE unsigned encode_band(const Band *b, unsigned shift, unsigned *high)
{
    int a = __builtin_abs(b->alternating);
    *high = a > __builtin_abs(b->sum) && a > b->magnitude/2;
    return pack8((*high ? b->alternating : b->sum) >> shift);
}

INLINE void write_point(Machine *s, unsigned base, unsigned point,
                        const Band bands[2], unsigned shift)
{
    unsigned left_high, right_high;
    unsigned l = encode_band(&bands[0],shift,&left_high);
    unsigned r = encode_band(&bands[1],shift,&right_high);
    unsigned group = base + (point >> 3)*9, bit = point & 7;
    unsigned flags = (uint16_t)s->live[group+8];
    flags = (flags & ~(0x101u << bit)) | ((left_high | (right_high << 8)) << bit);
    store_live(s,group+bit,l | (r << 8));
    store_live(s,group+8,flags);
}

INLINE void record(Machine *s, int l, int r)
{
    unsigned pos=s->head[0], m=s->head[1], f=s->head[2];
    if (s->active) preserve(s,2*pos);
    s->live[2*pos] = l >> 8;
    s->live[2*pos+1] = r >> 8;
    for (unsigned ch=0; ch<2; ++ch) {
        int v = ch ? r : l;
        Band *b = &s->group4[ch];
        b->sum += v;
        b->alternating += (m & 1) ? -v : v;
        b->magnitude += __builtin_abs(v);
    }
    if ((m & 3) == 3) {
        write_point(s,MID_BANK,m >> 2,s->group4,2);
        for (unsigned ch=0; ch<2; ++ch) {
            Band *a=&s->group16[ch], *b=&s->group4[ch];
            a->sum += b->sum;
            a->alternating += b->alternating;
            a->magnitude += b->magnitude;
            b->sum = b->alternating = b->magnitude = 0;
        }
        if ((f & 15) == 15) {
            write_point(s,FAR_BANK,f >> 4,s->group16,4);
            for (unsigned ch=0; ch<2; ++ch) {
                Band *b=&s->group16[ch];
                b->sum = b->alternating = b->magnitude = 0;
            }
        }
    }
    s->head[0] = pos+1 == NEAR ? 0 : pos+1;
    s->head[1] = m+1 == MID_POINTS*4 ? 0 : m+1;
    s->head[2] = f+1 == FAR_POINTS*16 ? 0 : f+1;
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
    s->span = 2*s->length;
    s->speed = 2;
    s->phase = s->skipped = s->count = 0;
    if (p[CHAOS] && noise(&s->chaos_rng)*100u < ((unsigned)p[CHAOS] << 16)) {
        unsigned bits = noise(&s->chaos_rng);
        int speed = (bits & 4) ? ((bits & 8) ? 1 : 4) : 2;
        s->speed = (bits & 1) ? -speed : speed;
        s->phase = (bits & 2) ? (unsigned)((noise(&s->chaos_rng) * (1.f/65536.f)) * s->span) :
                   s->speed < 0 ? s->span-2 : 0;
        s->skipped = (bits & 0x70) == 0;
    }
}

INLINE void capture(Machine *s)
{
    for (unsigned i=0; i<3; ++i) s->anchor[i] = s->head[i];
    for (unsigned i=0; i<ROOTS; ++i) s->root[i] = 0;
    s->cache[0].key = s->cache[1].key = 0;
    s->active = 1;
    s->grain_error = .5f;
    s->count = s->length;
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

INLINE void read_point(const Machine *s, unsigned bank, unsigned point, unsigned odd, int v[2])
{
    unsigned group = bank + (point >> 3)*9, bit = point & 7;
    unsigned pair = (uint16_t)load_frozen(s,group+bit);
    unsigned flags = odd ? (uint16_t)load_frozen(s,group+8) >> bit : 0;
    int l=unpack8(pair & 255), r=unpack8(pair >> 8);
    v[0] = flags & 1 ? -l : l;
    v[1] = flags & 256 ? -r : r;
}

// Fit a polynomial through neighbouring cell averages and remove the box
// aperture. Cache the coefficients across samples in the same cell. Separate
// even/odd entries allow native polarity changes without refitting the curve.
INLINE void prepare_cell(const Machine *s, Cell *cell, unsigned mid,
                         unsigned bank, unsigned k, unsigned points, unsigned odd)
{
    int a[2], b[2], c[2], aa[2], cc[2];
    read_point(s,bank,k ? k-1 : points-1,odd,a);
    read_point(s,bank,k,odd,b);
    read_point(s,bank,k+1 == points ? 0 : k+1,odd,c);
    if (!mid) {
        read_point(s,bank,k < 2 ? k+points-2 : k-2,odd,aa);
        read_point(s,bank,k+2 >= points ? k+2-points : k+2,odd,cc);
    }
    float m2 = mid ? 15.f/192.f : 255.f/3072.f;
    const float m4 = (255.f*761.f)/(240.f*65536.f);
    for (unsigned ch=0; ch<2; ++ch) {
        float *q = cell->coeff[ch];
        float fourth=0.f, third=0.f, second=0.f, first=0.f;
        // Preserve flat plateaus on both sides of a hard step.
        if (a[ch]!=b[ch] && b[ch]!=c[ch]) {
            if (!mid) {
                fourth = ((aa[ch]+cc[ch])-4*(a[ch]+c[ch])+6*b[ch])*(1.f/24.f);
                third = ((cc[ch]-aa[ch])-2*(c[ch]-a[ch]))*(1.f/12.f);
            }
            second = (a[ch]-2*b[ch]+c[ch])*.5f - (1.f+6.f*m2)*fourth;
            first = (c[ch]-a[ch])*.5f - (1.f+3.f*m2)*third;
        }
        q[0]=b[ch]-m2*second-m4*fourth; q[1]=first; q[2]=second; q[3]=third; q[4]=fourth;
    }
    cell->key = bank+k+1;
}

INLINE int interpolate(const float *q, float t)
{
    float v = q[0] + t*(q[1]+t*(q[2]+t*(q[3]+t*q[4])));
    return v >= 8388607.f ? 8388607 : v <= -8388608.f ? -8388608 : (int)v;
}

INLINE void playback(Machine *s, const uint8_t *p, int wet[2])
{
    unsigned age = s->length - (s->phase >> 1);
    int next = (int)s->phase + s->speed;
    int step = (next >> 1) - (int)(s->phase >> 1);
    int l, r;
    if (age <= NEAR) {
        unsigned pos = s->anchor[0]+NEAR-age;
        if (pos >= NEAR) pos -= NEAR;
        unsigned word = pos*2;
        const int16_t *src = (saved(s,word) ? s->frozen : s->live) + word;
        l = src[0]*256; r = src[1]*256;
        if (p[DESTROY] && (step || s->count+1 == s->length)) {
            preserve(s,word);
            s->frozen[word] = erode(l,p[DESTROY]) >> 8;
            s->frozen[word+1] = erode(r,p[DESTROY]) >> 8;
        }
    } else {
        unsigned mid = age <= MID, shift = mid ? 2 : 4, width = 1u << shift;
        unsigned bank = mid ? MID_BANK : FAR_BANK, points = mid ? MID_POINTS : FAR_POINTS;
        unsigned capacity = points << shift;
        unsigned pos = s->anchor[mid ? 1 : 2]+capacity-age;
        if (pos >= capacity) pos -= capacity;
        unsigned k = pos >> shift, sub = pos & (width-1);
        Cell *cell = &s->cache[pos & 1];
        if (cell->key != bank+k+1) prepare_cell(s,cell,mid,bank,k,points,pos&1);
        float t = (sub+.5f)*(mid ? .25f : .0625f) - .5f;
        l = interpolate(cell->coeff[0],t);
        r = interpolate(cell->coeff[1],t);
        if (p[DESTROY] && ((unsigned)((int)sub+step) >= width || s->count+1 == s->length)) {
            unsigned word = bank + (k >> 3)*9 + (k & 7);
            unsigned pair = (uint16_t)load_frozen(s,word);
            s->cache[0].key = s->cache[1].key = 0;
            preserve(s,word);
            s->frozen[word] = packed(erode(unpack8(pair & 255),p[DESTROY]),
                                     erode(unpack8(pair >> 8),p[DESTROY]));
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

// Preserve the original 0..100 preset values. The twelve appended steps
// are dB above unity; gain is applied after the dry/wet mix.
INLINE float output_gain(unsigned value)
{
    if (value <= 100) return value*.01f;
    unsigned db=value-100;
    float gain = db & 1 ? 1.12201845f : 1.f;
    if (db & 2) gain *= 1.25892541f;
    if (db & 4) gain *= 1.58489319f;
    if (db & 8) gain *= 2.51188643f;
    return gain;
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
        if (!s->binding) {
            s->density_rng = 0x189ac71du;
            s->chaos_rng = 0xc651ab3bu;
        }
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
    float wet_gain = p[MIX]*.01f, volume = output_gain(p[VOLUME]);
    unsigned hold_length = 1 + p[DEGRADE]*p[DEGRADE]/300;
    unsigned crush = (p[DEGRADE]*21 + 99)/100;
    int mask = -(int)(1u << crush);
    for (unsigned i = 0; i < frames; ++i, pcm += 2) {
        if (!p[LATCH]) {
            if (!s->frame_left) {
                s->frame_left = next_length(s->frame_period,&s->frame_error);
                if (p[DENSITY] && noise(&s->density_rng)*100u < ((unsigned)p[DENSITY] << 16))
                    trigger = 1;
                else s->active = 0;
            }
            --s->frame_left;
        }
        if (trigger) {
            capture(s);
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
