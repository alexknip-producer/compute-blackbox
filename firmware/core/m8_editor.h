// SPDX-License-Identifier: GPL-3.0-only
enum { ED_STATE=35, ED_SLOT, ED_NAMES, ED_EDIT, ED_CHOICES };
enum { ED_PARAM=1, ED_ENABLE, ED_REMOVE=4, ED_ADD, ED_ROUTE,
       ED_SCENE, ED_NAME, ED_LOAD, ED_SAVE, ED_CREATE, ED_LATENCY, ED_GATE, ED_BPM, ED_MIDI_BPM, ED_SCENE_COLOR, ED_MOVE, ED_PRESET_COLOR, ED_SAVE_AS, ED_EMPTY };

static uint32_t editor_hash(uint32_t hash, const void *data, unsigned n)
{
    const uint8_t *p=data;
    while (n--) hash=(hash ^ *p++)*16777619u;
    return hash;
}

// Called only in foreground. No Flash reads or audio locks for polling.
static uint32_t editor_revision(void)
{
    llp_capture(&llp_edit);
    uint32_t stamp[]={llp_generation, library.revision, llp_active, llp_missing, master_bpm};
    uint32_t hash=editor_hash(2166136261u,stamp,sizeof stamp);
    for (unsigned i=0; i<FX_SLOTS; ++i)
        if (fx_live.slot[i]) hash=editor_hash(hash,&fx_live.slot[i]->crc,4);
    return editor_hash(hash,&llp_edit,sizeof llp_edit);
}

static unsigned editor_action(unsigned op, const uint8_t *v, unsigned n)
{
    if (op==ED_NAME) return rename_preset(v,n);
    if (op==ED_ADD && n==9) {
        for (unsigned i=0; i<STORE_SLOTS; ++i)
            if (!library.entries[i].kind && library.entries[i].id==fx_u32(v) && library.entries[i].generation==fx_u32(v+4)) return chain_add(i,v[8]);
        return FX_NOT_INSTALLED;
    }
    if (!n) return FX_FORMAT;
    unsigned a=v[0];
    if (op==ED_PRESET_COLOR && n==1 && a<8) {set_preset_color(&llp_edit,a); return FX_OK;}
    if (op==ED_SAVE_AS && n>=2 && n<=2+FX_SLOTS)
        return store_working_preset(a,0,v+2,n-2,v[1]);
    if (op==ED_EMPTY && n==1 && a<LLP_SLOTS) return llp_load(a,1);
    if (op==ED_SCENE_COLOR && n==3 && a<LLP_SCENES) {
        llp_edit.scene_color[a]=fx_u16(v+1);
        return FX_OK;
    }
    if (op==ED_SCENE && n==1) return llp_scene(a);
    if (op==ED_LOAD && n==1 && a<LLP_SLOTS) return llp_apply(a);
    if ((op==ED_SAVE || op==ED_CREATE) && n==1 && a<LLP_SLOTS)
        return llp_save(a,op==ED_CREATE);
    if (op==ED_MIDI_BPM && n==1) return llp_set_midi_bpm(a);
    if (op==ED_BPM && n==1) return llp_set_bpm(a);
    if (op==ED_ROUTE && n==1) return chain_route(a);
    if (op==ED_LATENCY && n==2 && a<6) return set_latency(latency_modes[a],v[1]);
    if (op==ED_GATE && n==4 && a<=1 && v[1]<GATE_THRESHOLDS && v[2]<GATE_CHOICES && v[3]<GATE_CHOICES) {
        if (a!=gate.enabled) panel_gate_toggle();
        if (a!=gate.enabled) return FX_MODE;
        gate.threshold=v[1]; gate.attack=v[2]; gate.release=v[3];
        return FX_OK;
    }
    if (a>=FX_SLOTS) return FX_BOUNDS;
    if (op==ED_MOVE && n==2) return chain_move(a,v[1]);
    if (op==ED_REMOVE && n==1) return chain_remove(a);
    FxInstance *inst=fx_live.slot[a];
    if (!inst) return FX_ORDER;
    if (op==ED_ENABLE && n==2 && v[1]<=1)
        return ((fx_live.enabled>>a)&1)==v[1] ? FX_OK : fx_toggle(a);
    if (op==ED_PARAM && n==4 && v[1]<inst->image[32]) {
        unsigned value=fx_u16(v+2);
        FxControl c=fx_control(inst->image,v[1]);
        if (value<c.min || value>c.max || (value-c.min)%c.step) return FX_BOUNDS;
        fm1_irq_off();
        fx_put(inst->image,inst->value,v[1],value);
        fm1_irq_on();
        return FX_OK;
    }
    return FX_FORMAT;
}

static unsigned editor_exchange(const uint8_t *p, unsigned n, uint8_t *out, unsigned *size)
{
    static uint8_t last_edit[13+FX_SLOTS] __attribute__((section(".noinit")));
    static unsigned last_size;
    *size=0;
    if (n<7 || !fx_u32(p+1)) return FX_FORMAT;
    unsigned index=fx_u16(p+5);
    if (p[0]==ED_EDIT && n==last_size && !memcmp(last_edit,p,n)) return FX_OK;
    uint32_t rev=editor_revision();
    if (p[0]==ED_STATE && n==7 && index<=1) {
        memcpy(out,&rev,4);
        memcpy(out+4,&llp_generation,4);
        memcpy(out+8,&library.revision,4);
        unsigned limit=directory_bank<0 ? (0x80000-M6_STORE_LO)/M6_SECTOR : STORE_SECTORS;
        unsigned free_bytes=0;
        if (store_ready)
            for (unsigned i=2; i<limit; ++i) if (!library.owner[i]) free_bytes+=STORE_PAYLOAD;
        memcpy(out+12,&free_bytes,4);
        out[16]=llp_active<0 ? 255 : llp_active;
        out[17]=llp_edit.scene;
        out[18]=fx_live.parallel;
        out[19]=llp_edit.latency;
        out[20]=dsp_limit;
        out[21]=gate.enabled; out[22]=gate.threshold; out[23]=gate.attack; out[24]=gate.release;
        out[25]=active_mode<0 ? 0 : dma.mode->frames;
        memcpy(out+26,llp_edit.enabled,8);
        memcpy(out+34,&llp_missing,2);
        preset_name(&llp_edit,(char *)out+36);
        for (unsigned i=0; i<FX_SLOTS; ++i) memcpy(out+53+i*4,&llp_edit.slot[i].id,4);
        out[117]=preset_bpm;
        out[118]=midi_bpm_on;
        out[119]=master_bpm;
        memcpy(out+120,llp_edit.scene_color,sizeof llp_edit.scene_color);
        *size=120+sizeof llp_edit.scene_color;
        if (index) out[(*size)++]=preset_color(&llp_edit);
        return FX_OK;
    }
    if (n<11 || fx_u32(p+7)!=rev) return FX_ORDER;
    if (p[0]==ED_NAMES && n==11 && index==LLP_SLOTS) {
        memcpy(out,preset_palette,sizeof preset_palette);
        *size=sizeof preset_palette;
        for (unsigned i=0;i<LLP_GROUPS;++i) {
            memcpy(out+*size,llp_groups[i].color,LLP_PER_GROUP);
            *size+=LLP_PER_GROUP;
        }
        return FX_OK;
    }
    if (p[0]==ED_NAMES && n==11 && index<LLP_SLOTS) {
        for (; index<LLP_SLOTS && *size<6*(FX_SLOTS+2); ++index) {
            out[(*size)++]=!!llp_exists(index);
            memcpy(out+*size,llp_groups[index/8].name[index%8],FX_SLOTS+1);
            *size+=FX_SLOTS+1;
        }
        return FX_OK;
    }
    if (p[0]==ED_CHOICES && n==13 && index<FX_SLOTS) {
        FxInstance *inst=fx_live.slot[index];
        unsigned field=p[11], first=p[12];
        if (!inst || field>=inst->image[32]) return FX_BOUNDS;
        FxControl c=fx_control(inst->image,field);
        unsigned count=1+(c.max-c.min)/c.step;
        if (!fx_choice(inst->image,field,c.min) || first>=count) return FX_BOUNDS;
        for (unsigned i=first; i<count && i<first+8; ++i) {
            memcpy(out+*size,fx_choice(inst->image,field,c.min+i*c.step),12);
            *size+=12;
        }
        return FX_OK;
    }
    if (p[0]==ED_SLOT && n==12 && index<FX_SLOTS) {
        FxInstance *inst=fx_live.slot[index];
        unsigned first=p[11];
        if (!inst || (first%4 || (first && first>=inst->image[32]))) return FX_BOUNDS;
        memcpy(out,inst->image+40,20);
        out[20]=inst->image[32];
        *size=21;
        for (unsigned i=first; i<out[20] && i<first+4; ++i) {
            const uint8_t *param=fx_param(inst->image,i);
            uint8_t *d=out+*size;
            memset(d,0,22);
            memcpy(d,param,(inst->image[6]==2 || inst->image[6]==3) ? 8 : 12);
            FxControl c=fx_control(inst->image,i);
            unsigned value=fx_get(inst,i);
            memcpy(d+12,&c.min,2); memcpy(d+14,&c.max,2);
            memcpy(d+16,&c.step,2); memcpy(d+18,&value,2); d[20]=c.ms;
            if (fx_choice(inst->image,i,value)) d[21]=1+(c.max-c.min)/c.step;
            *size+=22;
        }
        return FX_OK;
    }
    if (p[0]!=ED_EDIT || n>sizeof last_edit) return FX_FORMAT;
    unsigned rc=editor_action(index,p+11,n-11);
    if (!rc) {
        memcpy(last_edit,p,n);
        last_size=n;
        panel_dirty=1;
    }
    return rc;
}
