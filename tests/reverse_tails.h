// SPDX-License-Identifier: GPL-3.0-only
extern LlfxProcess reverse_process;
static void test_reverse_tails(const char *path)
{
    unsigned size=read_file(path,fx_transfer,sizeof fx_transfer);
    assert(!fx_validate(fx_transfer,size));
    FxInstance *inst=fx_instances;
    *inst=(FxInstance){.image=fx_transfer,.state=fx_state_pool,.process=reverse_process};
    FxSetup on={.slot={inst},.enabled=1}, off={0};
    unsigned count=inst->image[32];
    for (unsigned i=0;i<count;++i) fx_put(inst->image,inst->value,i,fx_control(inst->image,i).initial);
    assert(fx_get(inst,count-1)==1);
    fx_put(inst->image,inst->value,0,250);
    fx_put(inst->image,inst->value,1,0);
    for (int tails=1;tails>=0;--tails) {
        fx_put(inst->image,inst->value,count-1,tails);
        fx_live=on;
        for (unsigned t=0;t<3000;t+=8) {
            int32_t pcm[16]={0};
            if (t==2400) pcm[0]=pcm[1]=2000000;
            fx_process(inst,pcm,8);
        }
        sync_tail_commit(&off);
        fx_live=off;
        assert(!!sync_tails.ringing==tails);
        if (tails) {
            FxSetup staged={0};
            assert(!fx_stage(&staged,fx_transfer,size,0,0) && staged.slot[0]==inst);
        }
        unsigned heard=0;
        for (unsigned t=3000;t<130000;t+=8) {
            int32_t dry[16]={0},out[16];
            dry[1]=4321; // bypassed guitar stays stereo and never excites the delay
            const int32_t *mixed=wet_finish(dry,out,8,1);
            if (memcmp(dry,mixed,sizeof dry)) ++heard;
            if (!tails && t==3000) { sync_tail_commit(&on); fx_live=on; }
            if (!tails) {
                memset(out,0,sizeof out);
                fx_process(inst,out,8);
                for (unsigned i=0;i<16;++i) assert(!out[i]);
            }
        }
        assert(!!heard==tails && !sync_tails.ringing);
    }
    puts("PASS reverse delay spillover after removal, silence reclamation, hard cut and rapid re-enable");
}
