// SPDX-License-Identifier: GPL-3.0-or-later
// OpenPocket's two polyphase IIR stages, specialized for one base-rate sample.
INLINE float allpass(px_hb *f, int i, float x, float k)
{
    float y = k * (x - f->y[i]) + f->x[i];
    f->x[i] = x;
    f->y[i] = y;
    return y;
}

INLINE float even_branch(px_hb *f, float x)
{
    x = allpass(f, 0, x, .062889286f);
    x = allpass(f, 1, x, .424695820f);
    return allpass(f, 2, x, .782113520f);
}

INLINE float odd_branch(px_hb *f, float x)
{
    x = allpass(f, 3, x, .224015205f);
    x = allpass(f, 4, x, .616864442f);
    return allpass(f, 5, x, .927573355f);
}

INLINE void up4(px_hb *st, float x, float *out)
{
    float a = even_branch(st, x), b = odd_branch(st, x);
    out[0] = allpass(st + 1, 0, a, .132097462f);
    out[1] = allpass(st + 1, 1, a, .574998436f);
    out[2] = allpass(st + 1, 0, b, .132097462f);
    out[3] = allpass(st + 1, 1, b, .574998436f);
}

INLINE float down4(px_hb *st, const float *in)
{
    float a = .5f * (allpass(st + 2, 0, in[1], .132097462f) + allpass(st + 2, 1, in[0], .574998436f));
    float b = .5f * (allpass(st + 2, 0, in[3], .132097462f) + allpass(st + 2, 1, in[2], .574998436f));
    return .5f * (even_branch(st + 3, b) + odd_branch(st + 3, a));
}
