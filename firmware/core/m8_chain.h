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

static __attribute__((noinline,minsize)) unsigned chain_remove(unsigned slot)
{
    if (slot>=FX_SLOTS) return FX_BOUNDS;
    FxSetup next=fx_live;
    next.slot[slot]=0;
    next.enabled &= ~(1u<<slot);
    unsigned rc=fx_live.slot[slot] ? fx_publish_edit(&next) : FX_OK;
    if (!rc) {
        llp_forget(slot);
        llp_bind_chain();
        if (page==FX_VIEW || page==FX_EDIT) panel_select_remaining();
    }
    return rc;
}

// The source takes the destination index. Each intervening slot moves once.
static unsigned moved_slot(unsigned slot, unsigned from, unsigned to)
{
    if (slot==from) return to;
    if (from<slot && slot<=to) return slot-1;
    if (to<=slot && slot<from) return slot+1;
    return slot;
}

static unsigned moved_mask(unsigned mask, unsigned from, unsigned to)
{
    unsigned result=0;
    for (unsigned i=0;i<FX_SLOTS;++i)
        if (mask & (1u<<i)) result |= 1u<<moved_slot(i,from,to);
    return result;
}

static void panel_slots_moved(unsigned from,unsigned to);

static __attribute__((noinline,minsize)) unsigned chain_move(unsigned from, unsigned to)
{
    if (from>=FX_SLOTS || to>=FX_SLOTS) return FX_BOUNDS;
    if (fx_live.parallel && (from>=2 || to>=2)) return FX_PARALLEL;
    if (!fx_live.slot[from] && !(llp_missing & (1u<<from))) return FX_ORDER;
    if (from==to) return FX_OK;

    LlpPreset saved=llp_edit;
    llp_capture(&saved);
    FxSetup next=fx_live;
    for (unsigned i=0;i<FX_SLOTS;++i)
        next.slot[moved_slot(i,from,to)]=fx_live.slot[i];
    next.enabled=moved_mask(fx_live.enabled,from,to);
    unsigned rc=fx_publish_route(&next,DMA_TOPOLOGY);
    if (rc) return rc;

    llp_edit=saved;
    for (unsigned i=0;i<FX_SLOTS;++i) {
        unsigned dest=moved_slot(i,from,to);
        llp_edit.slot[dest]=saved.slot[i];
        memcpy(llp_edit.extra[dest],saved.extra[i],sizeof saved.extra[i]);
        // Preset name letters are stored by position, independently of LLFX.
        llp_edit.slot[dest].name_char=saved.slot[dest].name_char;
    }
    llp_missing=moved_mask(llp_missing,from,to);
    for (unsigned s=0;s<LLP_SCENES;++s)
        llp_edit.enabled[s]=moved_mask(saved.enabled[s],from,to);
    for (unsigned i=0;i<8;++i) {
        LlpMapping *m=&llp_edit.midi[i];
        if (m->used) m->slot=moved_slot(m->slot,from,to);
    }
    if (llp_learning) llp_learn_slot=moved_slot(llp_learn_slot,from,to);
    fx_selected=moved_slot(fx_selected,from,to);
    panel_slots_moved(from,to);
    return FX_OK;
}

static unsigned chain_add(unsigned entry,unsigned slot)
{
    if (!store_ready) return FX_IO;
    if (entry>=STORE_SLOTS || library.entries[entry].kind || !library.entries[entry].id) return FX_NOT_INSTALLED;
    unsigned end=fx_live.parallel ? 2 : FX_SLOTS;
    if (slot>=end) return fx_live.parallel ? FX_PARALLEL : FX_BOUNDS;
    if (store_damaged[entry]) return FX_DAMAGED;
    if (fx_live.slot[slot] || (llp_missing & (1u<<slot))) return FX_SLOT_USED;
    fx_upload.id=0;
    return store_activate(library.entries[entry].id,library.entries[entry].generation,slot,fx_live.parallel);
}

static unsigned chain_route(unsigned parallel)
{
    if (parallel>1 || (parallel && (llp_missing & ~3u))) return FX_BOUNDS;
    FxSetup next=fx_live;
    next.parallel=parallel;
    return fx_publish_route(&next,DMA_TOPOLOGY);
}
