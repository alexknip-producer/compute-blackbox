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
    assert(output[0]==8388607 && output[1]==-8388608);

    graph.enabled=0;
    wet_commit(&graph);
    wet.sent=0;
    assert(wet_finish(input,output,8,1)==output);
    assert(abs(output[2]-(int)(input[2]-50000*1.995262315))<=1);
    assert(abs(output[3]-(int)(input[3]+75000*1.995262315))<=1);
}
