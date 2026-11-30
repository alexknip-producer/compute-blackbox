// SPDX-License-Identifier: GPL-3.0-only
// Shared foreground operations for the pedal and USB editor.
static void preset_name(const LlpPreset *p, char name[FX_SLOTS+1])
{
    for (unsigned i=0; i<FX_SLOTS; ++i) name[i]=p->slot[i].name_char;
    name[FX_SLOTS]=0;
}

static unsigned rename_preset(const uint8_t *name, unsigned n)
{
    if (n>FX_SLOTS) return FX_BOUNDS;
    for (unsigned i=0; i<n; ++i) if (name[i]<32 || name[i]>126) return FX_FORMAT;
    for (unsigned i=0; i<FX_SLOTS; ++i) llp_edit.slot[i].name_char=i<n ? name[i] : 0;
    return FX_OK;
}

static unsigned chain_remove(unsigned slot)
{
    if (slot>=FX_SLOTS) return FX_BOUNDS;
    FxSetup next=fx_live;
    next.slot[slot]=0;
    next.enabled &= ~(1u<<slot);
    unsigned rc=fx_live.slot[slot] ? fx_publish(&next) : FX_OK;
    if (!rc) {
        llp_forget(slot);
        if (page==FX_VIEW || page==FX_EDIT) panel_select_remaining();
    }
    return rc;
}

static unsigned exchange_bits(unsigned mask, unsigned a, unsigned b)
{
    unsigned different=((mask>>a)^(mask>>b))&1;
    return mask ^ (different<<a) ^ (different<<b);
}

// Swap two positions atomically, including bypass masks of inactive scenes,
// unresolved references and the MIDI assignments belonging to each instance.
static unsigned chain_swap(unsigned a, unsigned b)
{
    if (a>=FX_SLOTS || b>=FX_SLOTS) return FX_BOUNDS;
    llp_capture(&llp_edit);
    if (!llp_edit.slot[a].id || (fx_live.parallel && (a>=2 || b>=2))) return FX_ORDER;
    FxSetup next=fx_live;
    next.slot[a]=fx_live.slot[b];
    next.slot[b]=fx_live.slot[a];
    next.enabled=exchange_bits(next.enabled,a,b);
    unsigned rc=fx_publish(&next);
    if (rc) return rc;
    LlpInstance old=llp_edit.slot[a];
    uint8_t letter=llp_edit.slot[b].name_char;
    llp_edit.slot[a]=llp_edit.slot[b];
    llp_edit.slot[b]=old;
    llp_edit.slot[a].name_char=old.name_char;
    llp_edit.slot[b].name_char=letter;
    llp_missing=exchange_bits(llp_missing,a,b);
    for (unsigned s=0; s<4; ++s)
        llp_edit.enabled[s]=exchange_bits(llp_edit.enabled[s],a,b);
    for (unsigned i=0; i<8; ++i) {
        LlpMapping *m=&llp_edit.midi[i];
        if (m->slot==a) m->slot=b;
        else if (m->slot==b) m->slot=a;
    }
    if (fx_selected==a) fx_selected=b;
    else if (fx_selected==b) fx_selected=a;
    if (page==FX_VIEW || page==FX_EDIT) panel_effect_open(fx_selected);
    return FX_OK;
}

static unsigned chain_add(unsigned entry)
{
    if (!store_ready || entry>=STORE_SLOTS || library.entries[entry].kind || !library.entries[entry].id) return FX_ORDER;
    unsigned end=fx_live.parallel ? 2 : FX_SLOTS;
    unsigned slot=0;
    for (unsigned i=0; i<end; ++i)
        if (fx_live.slot[i] || (llp_missing & (1u<<i))) slot=i+1;
    if (slot==end) {
        slot=0;
        while (slot<end && (fx_live.slot[slot] || (llp_missing & (1u<<slot)))) ++slot;
    }
    if (slot==end) return FX_FULL;
    fx_upload.id=0;
    return store_activate(library.entries[entry].id,library.entries[entry].generation,slot,fx_live.parallel);
}

static unsigned chain_route(unsigned parallel)
{
    if (parallel>1 || (parallel && (llp_missing & ~3u))) return FX_BOUNDS;
    FxSetup next=fx_live;
    next.parallel=parallel;
    return fx_publish(&next);
}
