// SPDX-License-Identifier: GPL-3.0-only
// PITSCHMASCHINE's public parameter indices, including its 16 stored steps.
enum { PS_MODE, PS_A, PS_B, PS_RATE, PS_SYNC, PS_RETRIG, PS_MOMENTARY, PS_MOM_RETRIG,
       PS_GLIDE, PS_FEEDBACK, PS_DRY, PS_WET, PS_PATTERN, PS_DIRECTION, PS_STEPS,
       PS_GLISS_PITCH, PS_GLISS_TIME, PS_FIRST_STEP, PS_COUNT=PS_FIRST_STEP+16, PS_ALGORITHM=PS_COUNT, PS_FALL, PS_NEW_COUNT };
static int fx_pitsch(const FxInstance *inst)
{
    const uint8_t *p=inst->image,*m=fx_metadata(p);
    if (m ? !(m[9]&1) : fx_u32(p+12)!=0x5054534d) return 0;
    return (p[33]==4 && p[32]==PS_COUNT) || (p[33]==6 && p[32]==PS_NEW_COUNT);
}
// Keep MIDI/LLP field IDs stable, while the panel presents related controls together.
static unsigned ps_order(const FxInstance *inst,unsigned index)
{
    if (inst->image[33]!=6 || !index || index>=PS_NEW_COUNT) return index;
    if (index==1) return PS_ALGORITHM;
    if (index==PS_FIRST_STEP+1) return PS_FALL;
    return index-(index>PS_FIRST_STEP+1 ? 2 : 1);
}
static int ps_static_gliss_only(const FxInstance *inst,unsigned field)
{
    return inst->image[33]==6 && field==PS_MOMENTARY && fx_get(inst,PS_MODE)!=0;
}
static FxControl fx_view_control(const FxInstance *inst,unsigned field)
{
    FxControl c=fx_control(inst->image,field);
    if (ps_static_gliss_only(inst,field)) c.max=1;
    return c;
}
static int ps_visible(const FxInstance *inst,unsigned field)
{
    unsigned mode=fx_get(inst,PS_MODE);
    if (field==PS_MOM_RETRIG) return mode==1 || mode==2;
    if (field==PS_PATTERN) return 0;
    if (field==PS_A) return mode!=2;
    if (field==PS_B) return mode==1 || mode==3;
    if (field==PS_SYNC) return mode && !fx_get(inst,PS_RATE);
    if (field==PS_RATE || field==PS_RETRIG) return mode!=0;
    if (field==PS_GLISS_PITCH || field==PS_GLISS_TIME || field==PS_FALL) return (inst->image[33]!=6 || !mode) && fx_get(inst,PS_MOMENTARY)==2;
    if (field>=PS_FIRST_STEP && field<PS_COUNT) return mode==2;
    if (field>=PS_PATTERN && field<=PS_STEPS) return mode==2;
    return 1;
}
static int ps_signed(unsigned field)
{
    return field==PS_A || field==PS_B || field==PS_GLISS_PITCH || (field>=PS_FIRST_STEP && field<PS_COUNT);
}
static int fx_writable(const FxInstance *inst,unsigned field)
{
    return !fx_pitsch(inst) || field<PS_FIRST_STEP || field>=PS_COUNT || fx_get(inst,PS_PATTERN)==4;
}
static unsigned fx_display_value(const FxInstance *inst,unsigned field)
{
    if (ps_static_gliss_only(inst,field) && fx_get(inst,field)==2) return 0;
    if (!fx_writable(inst,field)) {
        const int8_t *bank=(const int8_t *)(fx_payload(inst->image)+fx_u16(inst->image+28));
        unsigned pattern=fx_get(inst,PS_PATTERN);
        if (pattern<4) return 24+bank[16*pattern+field-PS_FIRST_STEP];
    }
    return fx_get(inst,field);
}
