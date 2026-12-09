// SPDX-License-Identifier: GPL-3.0-only
// Exercise CPU0's real send, summing and spillover with a known stereo return.
static void test_wet_levels(const char *path)
{
    unsigned size=read_file(path,fx_transfer,sizeof fx_transfer);
    assert(fx_validate(fx_transfer,size)==FX_OK);
    FxInstance inst={.image=fx_transfer};
    FxSetup graph={.slot={&inst}, .enabled=1};
    memset(&wet,0,sizeof wet);
    for (unsigned i=0; i<inst.image[32]; ++i)
        fx_put(inst.image,inst.value,i,fx_control(inst.image,i).initial);
    wet_commit(&graph);
    assert(wet.owner==&inst && wet.dry_field && wet.wet_field);
    unsigned dry=wet.dry_field-1, echo=wet.wet_field-1;
    assert(fx_get(&inst,dry)==61 && fx_get(&inst,echo)<=54);
    int32_t input[16], output[16];
    for (unsigned i=0; i<16; i+=2) {
        input[i]=1000000;
        input[i+1]=-2000000;
    }
    wet.play=1;
    int32_t *ret=wet_banks[wet.play].pcm;
    for (unsigned i=0; i<16; i+=2) { ret[i]=-50000; ret[i+1]=75000; }

    // Full wet during startup or a missed job must emit exact silence.
    fx_put(inst.image,inst.value,dry,0);
    fx_put(inst.image,inst.value,echo,61);
    memcpy(output,input,sizeof output);
    wet_insert(&inst,output,8);
    for (unsigned i=0;i<16;++i) assert(!output[i]);
    assert(!memcmp(wet_banks[wet.capture].pcm,input,sizeof input));

    wet.playable=1;
    memcpy(output,input,sizeof output);
    wet_insert(&inst,output,8);
    assert(!memcmp(output,ret,sizeof output));
    fx_put(inst.image,inst.value,echo,0);
    int32_t last=ret[1];
    for (unsigned block=0; block<8; ++block) {
        memcpy(output,input,sizeof output);
        wet_insert(&inst,output,8);
        for (unsigned i=1;i<16;i+=2) {
            assert(output[i]>=0 && output[i]<last);
            last=output[i];
        }
    }
    assert(last==0 && output[14]==0);
    assert(!memcmp(wet_banks[wet.capture].pcm,input,sizeof input));

    const unsigned gains[][2]={{61,0},{67,0},{0,67},{67,67}};
    for (unsigned k=0; k<sizeof gains/sizeof gains[0]; ++k) {
        fx_put(inst.image,inst.value,dry,gains[k][0]);
        fx_put(inst.image,inst.value,echo,gains[k][1]);
        for (unsigned block=0;block<8;++block) {
            memcpy(output,input,sizeof output);
            wet_insert(&inst,output,8);
        }
        memcpy(output,input,sizeof output);
        wet_insert(&inst,output,8);
        double a=gains[k][0] ? (gains[k][0]==61 ? 1 : 1.995262315) : 0;
        double b=gains[k][1] ? 1.995262315 : 0;
        for (unsigned i=0;i<16;++i)
            assert(abs(output[i]-(int)(a*input[i]+b*ret[i]))<=1);
    }
    ret[0]=8388607; ret[1]=-8388608;
    memcpy(output,input,sizeof output);
    wet_insert(&inst,output,8);
    assert(abs(output[0]-(int)((input[0]+ret[0])*1.995262315))<=3);
    assert(abs(output[1]-(int)((input[1]+ret[1])*1.995262315))<=3);

    graph.enabled=0;
    wet_commit(&graph);
    wet.sent=0;
    assert(wet_finish(input,output,8,1)==output);
    assert(abs(output[2]-(int)(input[2]-50000*1.995262315))<=1);
    assert(abs(output[3]-(int)(input[3]+75000*1.995262315))<=1);
}

// An outstanding CPU1 job must stay pinned but never play after a hard bypass.
static void check_reset_job(void *state,const uint8_t *params,int32_t *pcm,unsigned frames)
{
    *(unsigned *)state+=params[FX_CONTROL_BYTES] ? 1 : 100;
    for (unsigned i=0;i<2*frames;++i) pcm[i]=123456;
}

static void test_tail_cut(const char *path)
{
    unsigned size=read_file(path,fx_transfer,sizeof fx_transfer), resets[2]={0};
    assert(!fx_validate(fx_transfer,size));
    FxInstance inst[2]={{.image=fx_transfer,.state=(void *)&resets[0],.process=check_reset_job},
                        {.image=fx_transfer,.state=(void *)&resets[1],.process=check_reset_job}};
    unsigned tails=fx_transfer[32]-1;
    assert(!strcmp(fx_choice(fx_transfer,tails,1),"On") && !strcmp(fx_choice(fx_transfer,tails,0),"Off"));
    FxSetup graph={.slot={inst},.enabled=1};
    memset(&wet,0,sizeof wet);
    for (unsigned k=0;k<2;++k) {
        for (unsigned i=0;i<fx_transfer[32];++i)
            fx_put(fx_transfer,inst[k].value,i,fx_control(fx_transfer,i).initial);
        assert(fx_get(inst+k,tails));
        fx_put(fx_transfer,inst[k].value,tails,0);
    }
    int32_t in[16],out[16];
    for (unsigned i=0;i<16;++i) in[i]=1000+i;
    wet_commit(&graph);
    wet_boundary();
    assert(wet.inflight && worker_busy());
    wet.playable=1;
    graph.enabled=0;
    wet_commit(&graph);
    assert(wet.cut && !wet.playable && wet.owner==inst && fx_reserved(&graph,2*FX_SLOTS+1)==inst);
    assert(wet_finish(in,out,8,1)==in);
    graph.slot[0]=inst+1; graph.enabled=1;
    wet_commit(&graph);
    assert(wet.owner==inst+1 && wet.capture!=wet.work && wet.discard);
    run_job();
    wet_boundary();
    assert(!wet.playable && wet.inflight && resets[0]==1);
    run_job(); wet_boundary();
    assert(wet.playable && resets[1]==1);
    // Rapid off/on on the same instance must reset history too.
    graph.enabled=0; wet_commit(&graph);
    graph.enabled=1; wet_commit(&graph);
    run_job(); wet_boundary();
    assert(!wet.playable);
    run_job(); wet_boundary();
    assert(wet.playable && resets[1]==102);
    graph.enabled=0; wet_commit(&graph);
    run_job(); wet_boundary();
    assert(!wet.owner && !wet.inflight && !worker_busy());

    // A bypassed tail can still have a live worker job when its slot is
    // removed. Keep that specific job pinned; discard its final return.
    FxInstance *retired=fx_instances+3;
    *retired=inst[0];
    fx_put(retired->image,retired->value,tails,1);
    graph=(FxSetup){.slot={retired},.enabled=1};
    wet_commit(&graph);
    wet_boundary();
    graph.enabled=0;
    wet_commit(&graph);
    assert(!wet.cut && wet.inflight && wet_retained(&graph)==retired);
    graph=(FxSetup){.retire=1u<<3};
    wet_commit(&graph);
    assert(wet.cut && wet.discard && !wet_retained(&graph));
    assert(fx_reserved(&graph,2*FX_SLOTS+1)==retired);
    run_job();
    wet_boundary();
    assert(!wet.inflight && !wet.owner && !wet.playable && !worker_busy());
}
