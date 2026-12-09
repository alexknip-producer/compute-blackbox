// SPDX-License-Identifier: GPL-3.0-only
// CPU0 spillover for synchronous modules that declare a silence window.
// Pin ringing instances even after their slot disappears from the live graph.
static struct {
    volatile uint32_t ringing;
    uint32_t half_gain;
} sync_tails;
static unsigned sync_quiet[FX_BANKS] __attribute__((section(".fx_states")));

static int fx_tails_on(const FxInstance *inst)
{
    unsigned n=inst->image[32];
    while (n && fx_control(inst->image,n-1).unit>=LLFX_UNIT_SYNC) --n;
    return !n || fx_control(inst->image,n-1).unit!=LLFX_UNIT_TAILS || fx_get(inst,n-1);
}

static int sync_has_tail(const FxInstance *inst)
{
    return inst && !inst->image[35] && fx_u16(inst->image+62);
}

static uint32_t sync_active(const FxSetup *g)
{
    uint32_t mask=0;
    for (unsigned i=0;i<FX_SLOTS;++i)
        if ((g->enabled & (1u<<i)) && sync_has_tail(g->slot[i]))
            mask |= 1u<<(g->slot[i]-fx_instances);
    return mask;
}

static uint32_t sync_tail_plan(const FxSetup *next)
{
    uint32_t active=sync_active(next), mask=sync_tails.ringing & ~active;
    for (uint32_t bits=sync_active(&fx_live) & ~active;bits;bits&=bits-1) {
        unsigned i=__builtin_ctz(bits);
        if (fx_tails_on(fx_instances+i)) mask |= 1u<<i;
    }
    return mask & ~next->retire;
}

static void sync_tail_commit(const FxSetup *next)
{
    uint32_t active=sync_active(next), mask=sync_tail_plan(next);
    for (uint32_t bits=sync_active(&fx_live) & ~active;bits;bits&=bits-1) {
        unsigned i=__builtin_ctz(bits), bit=1u<<i;
        if (!(mask & bit)) fx_instances[i].value[FX_CONTROL_BYTES]=1;
        sync_quiet[i]=0;
        if (fx_live.parallel && fx_live.slot[0] && fx_live.slot[1]) sync_tails.half_gain |= bit;
        else sync_tails.half_gain &= ~bit;
    }
    sync_tails.ringing=mask;
}

static const int32_t *sync_tail_finish(const int32_t *dry,int32_t *tx,unsigned n,int guitar)
{
    for (uint32_t bits=sync_tails.ringing;bits;bits&=bits-1) {
        unsigned i=__builtin_ctz(bits), bit=1u<<i;
        FxInstance *inst=fx_instances+i;
        if (fx_tails_on(inst)) {
            int32_t echo[EFFECT_FRAMES*2];
            memset(echo,0,2*n*sizeof *echo);
#if COMPUTE_M7
            if (inst->image[33]==3) {
                uint32_t first=clock_frame, phase=clock_phase;
                memcpy(inst->value+LLFX_AUDIO_FRAME,&first,4);
                memcpy(inst->value+LLFX_BEAT_PHASE,&phase,4);
            }
#endif
            inst->process(inst->state,inst->value,echo,n);
            unsigned loud=0;
            int divisor=(sync_tails.half_gain & bit) ? 2 : 1;
            for (unsigned j=0;j<2*n;++j) {
                int sample=echo[j]/divisor;
                loud |= sample>1 || sample< -1;
                if (guitar) tx[j]=wet_add(dry[j],sample);
            }
            if (guitar) dry=tx;
            sync_quiet[i]=loud ? 0 : sync_quiet[i]+n;
            if (sync_quiet[i]<48u*fx_u16(inst->image+62)) continue;
        }
        inst->value[FX_CONTROL_BYTES]=1;
        sync_tails.ringing &= ~bit;
    }
    return dry;
}
