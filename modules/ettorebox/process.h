// SPDX-License-Identifier: GPL-3.0-only
// Parameters are byte-aligned ABI 1.4 controls. The host owns and zeroes each instance.
INLINE int32_t encode(float x)
{
    return llfx_audio_sample(x * 8388608.f);
}

void llfx_process(void *state, const uint8_t *q, int32_t *pcm, unsigned frames)
{
    px_engine *e = state;
#ifdef OUTPUT_VOLUME
    llfx_volume_set(&e->volume,q[OUTPUT_VOLUME]);
#endif
    unsigned changed = !e->initialized;
#if LLFX_NATIVE_CLOCK && !defined(INDEPENDENT_HOLD)
    float sync_hz=llfx_clock_float(q,LLFX_SYNC_HZ);
    changed |= sync_hz!=e->last_sync_hz;
    e->last_sync_hz=sync_hz;
#endif
    for (unsigned j = 0; j < CONTROL_COUNT; ++j)
        changed |= e->last[j] != q[j];
    if (changed) {
#ifdef INITIALIZE
        if (!e->initialized) INITIALIZE(e, q);
#endif
        configure(e, q);
        for (unsigned j = 0; j < CONTROL_COUNT; ++j)
            e->last[j] = q[j];
        e->initialized = 1;
    }
#ifdef BEFORE_BLOCK
    BEFORE_BLOCK(e, q);
#endif
#ifdef NEUTRAL_DEPTH
    if (!NEUTRAL_DEPTH) {
        ADVANCE_NEUTRAL();
        return;
    }
#endif
    const float output_gain = OUTPUT_GAIN;
    for (unsigned i = 0; i < frames; ++i, pcm += 2) {
        float side = 0.f;
        float input = llfx_mono(pcm) * (1.f / 8388608.f);
        float mid = process_sample(e, input, &side);
#ifdef OUTPUT_VOLUME
        mid *= llfx_volume_tick(&e->volume); // these circuits have a mono output
#endif
#ifdef DRY_SIDE_GAIN
        float dry = DRY_SIDE_GAIN;
        mid -= input * dry;
        pcm[0] = llfx_audio_sample(pcm[0]*dry + (mid + side)*(8388608.f*output_gain));
        pcm[1] = llfx_audio_sample(pcm[1]*dry + (mid - side)*(8388608.f*output_gain));
#else
        pcm[0] = encode((mid + side) * output_gain);
        pcm[1] = encode((mid - side) * output_gain);
#endif
    }
}
