// SPDX-License-Identifier: GPL-3.0-only
// LMD1 foreground presentation trailer, following all migration rows.
enum { UI_HEADER=22, UI_SECTION=17, UI_RULE=8 };
static __attribute__((noinline)) const uint8_t *fx_ui(const uint8_t *p)
{
    const uint8_t *m=fx_metadata(p);
    if (!m || !(m[9]&16)) return NULL;
    const uint8_t *end=fx_labels_end(p)-2;
    return end-fx_u16(end-2);
}

static int ui_grid(const uint8_t *d,unsigned value)
{
    unsigned min=fx_u16(d+12);
    return value>=min && value<=fx_u16(d+14) && (value-min)%d[18]==0;
}
static int ui_range(const uint8_t *d,unsigned top)
{
    return !fx_u16(d+12) && fx_u16(d+14)==top && d[18]==1;
}
static unsigned fx_ui_validate(const uint8_t *p,const uint8_t *u,unsigned size)
{
    unsigned count=p[32];
    if (size<UI_HEADER+2 || fx_u16(u+size-2)!=size || u[0]>32 ||
        size!=UI_HEADER+2*count+UI_SECTION*u[0]+UI_RULE*u[1]+2) return FX_FORMAT;
    for (unsigned i=2;i<UI_HEADER;++i) {
        if (u[i]>count || (!u[2] && u[i])) return FX_FORMAT;
        if (!u[i]) {
            if (i>=6 && u[2]) return FX_FORMAT;
            continue;
        }
        const uint8_t *c=fx_param(p,u[i]-1);
        if (!fx_sequence(p) || ((i==2 || i>=6) && !ui_range(c,i==2 ? 4 : 48))) return FX_FORMAT;
        if (i>=6) for (unsigned j=6;j<i;++j) if (u[i]==u[j]) return FX_FORMAT;
    }
    const uint8_t *d=u+UI_HEADER;
    for (unsigned i=0;i<count;++i,d+=2) {
        if (d[0]>u[0] || d[1]>3) return FX_FORMAT;
        const uint8_t *c=fx_param(p,i);
        if ((d[1]==2 && !fx_u16(c+22)) ||
            (d[1]==3 && !ui_range(c,48))) return FX_FORMAT;
    }
    for (unsigned i=0;i<u[0];++i,d+=UI_SECTION)
        if (d[0]>2 || !fx_label(d+1,16)) return FX_FORMAT;
    unsigned foot=0;
    for (unsigned i=0;i<u[1];++i,d+=UI_RULE) {
        if (d[0]>=count || d[1]>2 || d[2]>count || d[3]>1 || (d[1]==1 && !d[2])) return FX_FORMAT;
        const uint8_t *c=fx_param(p,d[0]);
        unsigned max=fx_u16(d+6);
        if (d[1]==2 && (foot++ || p[33]!=2 || p[35] || !ui_range(c,2))) return FX_FORMAT;
        if (d[2]) {
            const uint8_t *src=fx_param(p,d[2]-1);
            unsigned value=fx_u16(d+4);
            if (d[3]) {
                if (!value) return FX_FORMAT;
                for (unsigned n=0;n<16;++n)
                    if ((value & (1u<<n)) && !ui_grid(src,n)) return FX_FORMAT;
            } else if (!ui_grid(src,value)) return FX_FORMAT;
        }
        if (d[1]==1 && !ui_grid(c,max)) return FX_FORMAT;
    }
    return FX_OK;
}

static __attribute__((noinline)) const uint8_t *fx_ui_rule(const FxInstance *inst,unsigned field,unsigned kind)
{
    const uint8_t *u=fx_ui(inst->image);
    if (!u) return NULL;
    const uint8_t *d=u+UI_HEADER+2*inst->image[32]+UI_SECTION*u[0];
    for (unsigned i=0;i<u[1];++i,d+=UI_RULE)
        if (d[0]==field && d[1]==kind) return d;
    return NULL;
}

// The original sequence profiles use implicit fields. New modules bind
// service roles by parameter reference, including each individual step.
static __attribute__((noinline)) unsigned fx_seq_ref(const FxInstance *inst,unsigned role)
{
    const uint8_t *u=fx_ui(inst->image);
    if (u) return u[2+role];
    if (!fx_pitsch(inst)) return 0;
    static const uint8_t legacy[]={PS_PATTERN+1,PS_RATE+1,PS_MOMENTARY+1,PS_MOM_RETRIG+1};
    return role<4 ? legacy[role] : PS_FIRST_STEP+1+role-4;
}

static __attribute__((noinline)) int fx_step_index(const FxInstance *inst,unsigned field)
{
    if (fx_seq_ref(inst,0))
        for (unsigned i=0;i<16;++i) if (fx_seq_ref(inst,4+i)==field+1) return i;
    return -1;
}

static int fx_signed_control(const FxInstance *inst,unsigned field)
{
    const uint8_t *u=fx_ui(inst->image);
    return u ? u[UI_HEADER+2*field+1]==3 : fx_pitsch(inst) && ps_signed(field);
}

static int fx_writable(const FxInstance *inst,unsigned field)
{
    const uint8_t *r=fx_ui_rule(inst,field,0);
    if (r && (!r[2] || !fx_meta_condition(inst,r[2],r[3],fx_u16(r+4)))) return 0;
    return fx_step_index(inst,field)<0 || fx_get(inst,fx_seq_ref(inst,0)-1)==4;
}

static FxControl fx_view_control(const FxInstance *inst,unsigned field)
{
    FxControl c=fx_control(inst->image,field);
    const uint8_t *r=fx_ui_rule(inst,field,1);
    if (r && fx_meta_condition(inst,r[2],r[3],fx_u16(r+4))) c.max=fx_u16(r+6);
    else if (!fx_ui(inst->image) && fx_pitsch(inst) && ps_static_gliss_only(inst,field)) c.max=1;
    return c;
}

static unsigned fx_display_value(const FxInstance *inst,unsigned field)
{
    int step=fx_step_index(inst,field);
    if (step>=0) {
        unsigned pattern=fx_get(inst,fx_seq_ref(inst,0)-1);
        const int8_t *bank=(const int8_t *)(fx_payload(inst->image)+fx_u16(inst->image+28));
        if (pattern<4) return 24+bank[16*pattern+step];
    }
    unsigned v=fx_get(inst,field);
    FxControl c=fx_view_control(inst,field);
    return v>c.max ? c.min : v;
}
