// SPDX-License-Identifier: GPL-3.0-only
// Exercise both foreground transports against the production staging and NOR code.
static unsigned peer_generation=1;
static int bt_editor_owns(uint32_t generation) { return generation==peer_generation; }
#include "../firmware/usb/library_transfer.h"

static unsigned library_cmd(unsigned op,unsigned token,unsigned pos,const uint8_t *data,unsigned len,int ble)
{
    uint8_t p[263], reply[STORE_REPLY_BYTES];
    p[0]=op; ota_wr32(p+1,token); p[5]=pos; p[6]=pos>>8;
    if (len) memcpy(p+7,data,len);
    if (ble) return wireless_library_request(p,7+len,peer_generation,ble>0);
    unsigned rc=usb_transfer_request(p);
    if (rc) return rc;
    return store_dispatch(p,7+len,reply) ? reply[7] : fx_request(p,7+len);
}

static void library_stage(unsigned token,const uint8_t *file,unsigned size,int ble)
{
    assert(!library_cmd(FX_BEGIN,token,size,(const uint8_t[2]){0},2,ble));
    unsigned chunk=ble ? 63 : 256;
    for (unsigned pos=0;pos<size;pos+=chunk) {
        unsigned count=size-pos<chunk ? size-pos : chunk;
        assert(!library_cmd(FX_WRITE,token,pos,file+pos,count,ble));
        if (!pos) assert(!library_cmd(FX_WRITE,token,pos,file+pos,count,ble));
        if (ble && fx_live.slot[0]) {
            int mode=active_mode;
            unsigned faults=dma.stats->faults;
            run_periods(1);
            assert(active_mode==mode && dma.stats->faults==faults);
        }
    }
}

static void library_delete(unsigned op,unsigned id,unsigned kind)
{
    for (unsigned i=0;i<STORE_SLOTS;++i) {
        const StoreEntry *e=&library.entries[i];
        if (e->id!=id || e->kind!=kind) continue;
        uint8_t key[8];
        ota_wr32(key,kind==STORE_IR ? id-1 : id);
        ota_wr32(key+4,e->generation);
        assert(library_cmd(op,90,0,key,8,-1)==18);
        assert(!library_cmd(op,90,0,key,8,1) && !e->id);
        return;
    }
    assert(0);
}

static void library_usage_test(void)
{
    memset(&library,0,sizeof library);
    library.revision=42;
    library.entries[0]=(StoreEntry){.id=10,.version=1,.generation=38,.size=2049,.name="Example"};
    library.entries[2]=(StoreEntry){.id=1,.version=1,.generation=39,.size=4000,.kind=STORE_IR,.name="Cab"};
    library.entries[6]=(StoreEntry){.id=1,.version=1,.generation=40,.size=68,.kind=STORE_MICRO};
    library.entries[77]=(StoreEntry){.id=20,.version=2,.generation=41,.size=4096,.legacy=1,.name="Legacy"};
    library.owner[2]=1;
    library.owner[3]=library.owner[4]=3;
    library.owner[5]=7;
    library.owner[64]=library.owner[65]=78;
    store_damaged[2]=1;
    directory_bank=-1;
    uint8_t request[8]={FX_LIST,137,0,0,0,0,0,1};
    uint8_t reply[STORE_REPLY_BYTES];
    unsigned writes=mutations, transfer=fx_upload.id;
    int mode=active_mode;
    fail_read=1;
    assert(!usb_transfer_request(request));
    assert(store_catalog_result(request,sizeof request,reply)==15+3*37);
    assert(!memcmp(reply,request,7) && !reply[7]);
    assert(fx_u32(reply+8)==42 && reply[12]==64 && reply[13]==58 && reply[14]==77);
    assert(fx_u32(reply+15)==10 && fx_u16(reply+30)==2049 && !memcmp(reply+32,"Example",8));
    const uint8_t *ir=reply+15+37, *micro=ir+37;
    assert(fx_u32(ir)==0 && ir[12]==STORE_IR && ir[13]==1 && ir[14]==2 && fx_u16(ir+15)==4000);
    assert(micro[12]==STORE_MICRO && micro[14]==1);
    request[5]=77;
    assert(store_catalog_result(request,sizeof request,reply)==15+37 && !reply[7] && !reply[14]);
    assert(fx_u32(reply+15)==20 && reply[29]==2 && fx_u16(reply+30)==4096);
    request[5]=0;
    directory_bank=0;
    assert(store_catalog_result(request,sizeof request,reply)==15+3*37 && reply[12]==78 && reply[13]==72);
    assert(store_catalog_result(request,7,reply)==8+2*33 && fx_u32(reply+8)==10 && fx_u32(reply+41)==20);
    assert(mutations==writes && active_mode==mode && fx_upload.id==transfer);
    fail_read=0;
}

static int library_transfer_test(const char *effect,const char *nam,const char *ir)
{
    uint8_t file[FX_CAPACITY];
    unsigned size=read_file(effect,file,sizeof file);
    const uint8_t begin[2]={0};
    usb.config=store_supported=require_drained=model_dsp_preemption=1;
    memset(nor,0xff,sizeof nor);
    assert(!llp_boot() && !store_mount());
    assert(library_cmd(FX_BEGIN,1,size,begin,2,-1)==18 && !fx_upload.id);
    assert(!library_cmd(FX_BEGIN,1,size,begin,2,0));
    assert(library_cmd(FX_BEGIN,2,size,begin,2,1)==20);
    assert(!library_cmd(FX_WRITE,1,0,file,256,0));
    usb_ms+=TRANSFER_TIMEOUT;
    assert(!library_cmd(FX_BEGIN,2,size,begin,2,1));
    assert(library_cmd(FX_BEGIN,3,size,begin,2,1)==20);
    assert(library_cmd(FX_WRITE,2,0,file,63,0)==20);
    assert(library_cmd(FX_PERSIST,2,size,NULL,0,1)==FX_ORDER);
    assert(!library_cmd(FX_WRITE,2,0,file,63,1));
    file[0]^=1;
    assert(library_cmd(FX_WRITE,2,0,file,63,1)==FX_ORDER);
    file[0]^=1;
    ++peer_generation;
    assert(library_cmd(FX_WRITE,2,63,file+63,63,1)==FX_ORDER);
    assert(!library_cmd(FX_BEGIN,3,size,begin,2,1));
    assert(!library_cmd(LIBRARY_ABORT,3,0,NULL,0,1));
    assert(library_cmd(FX_WRITE,3,0,file,63,1)==FX_ORDER);
    library_stage(4,file,size,0);
    assert(!library_cmd(FX_PERSIST,4,size,NULL,0,0));
    assert(!library_cmd(FX_PERSIST,4,size,NULL,0,0));
    uint32_t id=fx_u32(file+12), version=fx_u32(file+16);
    assert(library.entries[0].id==id && library.entries[0].version==version);

    uint8_t activate[10]={0};
    ota_wr32(activate,id);
    ota_wr32(activate+4,library.entries[0].generation);
    assert(!set_latency(DMA48_8,80));
    assert(!library_cmd(FX_ACTIVATE,18,0,activate,10,1));
    mode_is(8);
    // Alternate confirmed pedal removal with authorized BLE and USB loads.
    // Reusing the same descriptor and both SRAM ranges must be safe every time.
    FxInstance *original=fx_live.slot[0];
    const uint8_t *image=original->image, *state=original->state;
    for (unsigned i=0;i<12;++i) {
        chain_panel_open();
        confirm_open(ASK_CHAIN_REMOVE,0);
        confirm_choice=1;
        timings[0].retry_ram=1;
        timings[0].retry=1;
        assert(!confirm_push() && !fx_live.slot[0] && !timings[0].retry);
        assert(fx_room(&fx_live,size,0)==image);
        assert(fx_room(&fx_live,fx_state_bytes(file),1)==state);
        assert(!library_cmd(FX_ACTIVATE,100+i,0,activate,10,i%2));
        assert(fx_live.slot[0]==original && original->image==image && original->state==state);
        mode_is(8);
    }
    // Bypass via the panel, re-enable via the revision-checked editor command.
    chain_panel_open();
    chain_cursor=0;
    original->state[fx_state_bytes(file)-1]=0x4c;
    assert(chain_para_gesture(1,0) && chain_para_gesture(0,PARA_CLICK));
    assert(!fx_live.enabled && original->value[FX_CONTROL_BYTES]==SYNC_SCRUB);
    uint8_t enable[13]={ED_EDIT,120,0,0,0,ED_ENABLE,0};
    uint8_t reply[STORE_REPLY_BYTES];
    ota_wr32(enable+7,editor_revision());
    enable[12]=1;
    assert(store_result(enable,sizeof enable,reply)==8 && !reply[7] && fx_live.enabled==1);
    assert(!original->state[fx_state_bytes(file)-1] && scene_arm);
    ota_wr32(file+16,version+1);
    library_stage(5,file,size,1);
    assert(library_cmd(FX_PERSIST,5,size,NULL,0,1)==FX_CRC);
    assert(library.entries[0].version==version);
    assert(!library_cmd(LIBRARY_ABORT,5,0,NULL,0,1));
    ota_wr32(file+size-4,fx_crc32(file,size-4));
    library_stage(6,file,size,1);
    ++peer_generation; // loss after the final WRITE but before commit
    assert(library_cmd(FX_PERSIST,6,size,NULL,0,1)==FX_ORDER);
    assert(!set_latency(DMA48_16,80));
    mode_is(16);
    library_stage(7,file,size,1);
    cut_at=mutations+1;
    assert(library_cmd(FX_PERSIST,7,size,NULL,0,1)==FX_IO);
    cut_at=0;
    int mode=store_pause_audio();
    assert(mode==DMA48_16 && !store_mount() && library.entries[0].version==version);
    assert(store_resume_audio(mode));
    assert(!library_cmd(FX_PERSIST,7,size,NULL,0,1));
    unsigned revision=library.revision;
    assert(!library_cmd(FX_PERSIST,7,size,NULL,0,1) && library.revision==revision);
    ++peer_generation; // lost commit acknowledgement, query the committed directory
    assert(library_cmd(FX_PERSIST,7,size,NULL,0,1)==FX_ORDER);
    assert(library.entries[0].version==version+1);
    library_delete(FX_REMOVE,id,STORE_FX);

    size=read_file(nam,file,sizeof file);
    id=fx_u32(file+12);
    library_stage(8,file,size,1);
    assert(!library_cmd(FX_PERSIST,8,size,NULL,0,1));
    library_delete(FX_REMOVE,id,STORE_FX);

    size=read_file(ir,file,sizeof file);
    library_stage(9,file,size,1);
    assert(!library_cmd(IR_PERSIST,9,size,NULL,0,1));
    library_delete(IR_REMOVE,fx_u16(file+6)+1,STORE_IR);
    // Model an exhausted allocator without performing unnecessary NOR writes.
    memset(library.owner+2,1,sizeof library.owner-2);
    library_stage(10,file,size,1);
    assert(library_cmd(IR_PERSIST,10,size,NULL,0,1)==FX_FULL);
    library_usage_test();
    puts("PASS BLE LLFX update/remove, NAM, IR, lease, lost link, retry, CRC, full Flash and NOR failure");
    puts("PASS USERSPACE directory paging, legacy capacity, damaged allocations and read-only transfers");
    return 0;
}
