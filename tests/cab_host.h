// SPDX-License-Identifier: GPL-3.0-only
// Production NOR upload, loader, IRQ route and shared CPU1 dispatcher. Only
// the hardware registers, worker completion time and native bindings are modeled.
static unsigned persist_ir(uint8_t *file,unsigned n,unsigned token)
{
    uint8_t msg[7+256]={FX_BEGIN,token,0,0,0,n,n>>8,0,0};
    assert(!fx_request(msg,9));
    for (unsigned off=0;off<n;) {
        unsigned len=n-off<256?n-off:256;
        msg[0]=FX_WRITE; msg[5]=off; msg[6]=off>>8;
        memcpy(msg+7,file+off,len);
        assert(!fx_request(msg,len+7));
        off+=len;
    }
    msg[0]=IR_PERSIST; msg[5]=n; msg[6]=n>>8;
    unsigned rc=fx_request(msg,7);
    if (!rc) {
        unsigned before=mutations;
        assert(!fx_request(msg,7) && before==mutations);
        msg[0]=FX_PERSIST;
        assert(fx_request(msg,7)==FX_ORDER);
    }
    return rc;
}
static int test_cab_host(char **argv)
{
    static uint8_t cab[16000], ir[LIR_MAX+1];
    unsigned n=read_file(argv[1],cab,sizeof cab);
    delay_size=read_file(argv[2],delay_file,sizeof delay_file);
    unsigned len=read_file(argv[3],ir,sizeof ir);
    unsigned order=atoi(argv[4]);
    memset(nor,0xff,sizeof nor);
    store_supported=require_drained=1;
    assert(!store_mount() && !persist_ir(ir,len,1));
    assert(!store_boot_read());
    ir[len-1]^=1;
    assert(persist_ir(ir,len,2)==FX_CRC);
    ir[len-1]^=1;
    assert(!fx_install(cab,n,order,0));
    assert(!fx_install(delay_file,delay_size,1-order,0));
    FxInstance *c=fx_live.slot[order];
    assert(c->head && c->tail && c->state && wet.owner==fx_live.slot[1-order]);
    mode_is(8);
    fx_put(c->image,c->value,3,1);
    split_service();
    assert(spl.bound && spl.long_on && spl.state_size==51456);
    assert(((uintptr_t)spl.state%16)==0);
    mode_is(8);
    // Delay defaults to 363 ms, long after the last CAB reference sample.
    Master unity={.gain=GAIN_ONE,.position=50};
    unsigned faults=dma.stats->faults, before_wait=foreground_waits, wet_before=wet.misses;
    no_events=1; // Drive each eight-frame period explicitly below.
    // The modeled driver fed nonzero samples during its startup check.
    // Begin the impulse experiment at a fresh stream boundary.
    split_epoch();
    for (unsigned t=0;t<8256;t+=8) {
        int32_t in[16]={0},out[16];
        if (!t) { in[0]=65536; in[1]=-32768; }
        m3_transfer(&unity,in,out,16);
        run_job();
        for (unsigned i=0;i<8;++i) {
            unsigned at=t+i;
            int y=at==0 ? 65536 : at==511 ? 16384 : at==512 ? 32768 : at==8191 ? 8192 : 0;
            if (abs(out[2*i]-y)>16 || abs(out[2*i+1]+y/2)>16) {
                fprintf(stderr,"order %u sample %u got %d/%d expected %d faults %u misses %u/%u drops %u\n",
                        order,at,out[2*i],out[2*i+1],y,dma.stats->faults,wet.misses,spl.misses,spl.drops);
                abort();
            }
        }
    }
    assert(!spl.misses && !spl.drops && wet.misses==wet_before && faults==dma.stats->faults && before_wait==foreground_waits);
    // Hold the combined job across several return windows.
    int32_t zero[16]={0},out[16];
    unsigned limit=100;
    while (!spl.running && limit--) { run_job(); m3_transfer(&unity,zero,out,16); }
    assert(spl.running);
    for (unsigned i=0;i<140;++i) m3_transfer(&unity,zero,out,16);
    assert(spl.drops && spl.misses);
    unsigned epoch=spl.epoch;
    split_service();
    assert(!spl.long_on && spl.state && !fx_get(c,3) && spl.epoch!=epoch);
    run_job();
    split_service();
    assert(!spl.state && !spl.pending);
    fx_put(c->image,c->value,3,1);
    split_service();
    assert(spl.long_on);
    limit=150;
    while (!spl.running && limit--) { run_job(); m3_transfer(&unity,zero,out,16); }
    assert(spl.running);
    ir[20]='R'; // replace the same stable slot while CPU1 holds the old resource
    uint32_t crc=~0u;
    for(unsigned j=0;j<len-4;++j) {
        crc^=ir[j];
        for(unsigned b=0;b<8;++b) crc=(crc>>1)^((0u-(crc&1))&0xedb88320u);
    }
    crc=~crc;
    for(unsigned j=0;j<4;++j) ir[len-4+j]=crc>>(8*j);
    unsigned gen=spl.ir_generation;
    no_events=0; next_event=clock_ticks+period;
    assert(!persist_ir(ir,len,3));
    split_service();
    assert(spl.bound && spl.ir_generation!=gen && split_memory()->ir[20]=='R');
    unsigned pauses=foreground_waits;
    assert(!fx_toggle(order));
    split_service();
    assert(!spl.owner && !spl.long_on);
    assert(!fx_toggle(order));
    split_service();
    assert(spl.bound && pauses==foreground_waits);
    printf("PASS DMA8 %s: samples 0/511/512/8191, phase sharing, stalls, fallback, IR replacement and CRC\n",
           order ? "Delay -> CAB" : "CAB -> Delay");
    return 0;
}
