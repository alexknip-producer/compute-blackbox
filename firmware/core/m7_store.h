// SPDX-License-Identifier: GPL-3.0-only
// Little-endian LLP1. Array index identifies an instance, including duplicate IDs.
enum { LLP_PER_GROUP = 8, LLP_GROUPS = 5, LLP_SLOTS = LLP_PER_GROUP * LLP_GROUPS, LLP_SCENES = 4, LLP1_MAGIC = 0x31504c4c, LLP_MAGIC = 0x32504c4c, LLP_CURSOR = 0x31525543 };
typedef struct {
    uint32_t id;
    uint16_t parameter[FX_LEGACY_PARAMS];
    uint8_t count, name_char, reserved[2]; // one preset-name character per slot, in LLP1 padding
} LlpInstance;
typedef struct { uint8_t used, cc, slot, control; } LlpMapping;
typedef struct {
    LlpMapping midi[8];
    LlpInstance slot[FX_SLOTS];
    uint16_t enabled[LLP_SCENES];
    uint8_t scene, parallel, latency, limit;
    uint8_t gate_on, threshold, attack, release;
    uint8_t channel, scene_cc, usb_flags, bpm;
    uint16_t scene_color[LLP_SCENES];
} LlpPreset;

#include "../hardware/panel_palette.h"
// RGB565 values from the original COMPUTE category palette (284b146).
enum { PANEL_AMBER=0xfe00, PANEL_ORANGE=0xfb20, PANEL_CYAN=0x47ff, PANEL_BLUE=0x7d5f,
       PANEL_GREEN=0x8fe0, PANEL_PURPLE=0xc31f, PANEL_PINK=0xf8b2 };
static const uint16_t preset_palette[]={0xffe0,COMPUTE_ORANGE,COMPUTE_CYAN,PANEL_BLUE,
                                        PANEL_GREEN,PANEL_PURPLE,PANEL_PINK,PANEL_AMBER};
static const char *const preset_colors[]={"Yellow","Orange","Cyan","Blue","Lime","Purple","Pink","Amber"};
enum { OC_OFF, OC_AUTO, OC_ON };
static unsigned preset_clock_mode(const LlpPreset *p) { return p->usb_flags >> 6; }
static void set_preset_clock_mode(LlpPreset *p,unsigned mode)
{
    p->usb_flags=(p->usb_flags & 63) | (mode<<6);
}
static unsigned preset_color(const LlpPreset *p) {return (p->usb_flags>>3)&7;}
static void set_preset_color(LlpPreset *p,unsigned color) {p->usb_flags=(p->usb_flags&~0x38u)|(color<<3);}
static const uint16_t default_scene_colors[]={PANEL_CYAN,PANEL_ORANGE,PANEL_GREEN,PANEL_PURPLE};
enum { LLP1_PRESET_BYTES=436, LLP1_BANK_BYTES=20+LLP_PER_GROUP*LLP1_PRESET_BYTES };
typedef struct {
    uint32_t magic, generation, used, selected;
    LlpPreset preset[LLP_PER_GROUP];
    uint32_t crc;
} LlpBank;
typedef struct { uint32_t magic, generation, slot_scene, crc; } LlpCursor;
enum { LLP_LOG = (sizeof(LlpBank)+15)&~15u };
_Static_assert(sizeof(LlpInstance)==24 && sizeof(LlpPreset)==444 && __builtin_offsetof(LlpPreset,scene_color)==LLP1_PRESET_BYTES &&
               LLP_LOG+sizeof(LlpCursor)<=STORE_PAYLOAD,"LLP1 layout");
// Explicitly initialized on mount (NOLOAD on the board).
static LlpBank llp_bank __attribute__((section(".fx_states")));
typedef struct {
    uint32_t generation;
    uint16_t offset;
    int8_t side;
    uint8_t used, scene[LLP_PER_GROUP], color[LLP_PER_GROUP];
    char name[LLP_PER_GROUP][FX_SLOTS+1];
} LlpGroup;
static LlpGroup llp_groups[LLP_GROUPS] __attribute__((section(".fx_states")));
static int llp_cached = -1, llp_ready;
static unsigned llp_selected = LLP_SLOTS, llp_generation;
_Static_assert(LLP_HI - LLP_LO == 2*LLP_GROUPS*M6_SECTOR && LLP_HI <= 0xa3000,
               "preset sectors must fit below VM");

static unsigned llp_address(unsigned group, unsigned side)
{
    return LLP_LO + (2*group + side)*M6_SECTOR;
}

static int llp_exists(unsigned slot)
{
    return slot < LLP_SLOTS && (llp_groups[slot/LLP_PER_GROUP].used & (1u << (slot%LLP_PER_GROUP)));
}

static unsigned llp_last_scene(unsigned slot)
{
    return llp_groups[slot/LLP_PER_GROUP].scene[slot%LLP_PER_GROUP];
}
static int llp_read(unsigned addr, void *p, unsigned n);
static int llp_program(unsigned addr, const void *p, unsigned n);
static int llp_erase(unsigned addr);

static unsigned llp_crc(const void *p, unsigned n)
{
    return ota_crc16((const uint8_t *)p+4,n-8,0);
}

static int llp_packed(const LlpInstance *s)
{
    return (s->reserved[0]=='P' || s->reserved[0]=='N') && (s->reserved[1]=='4' || (s->reserved[1]&0xc0)==0x80);
}

// Old LLP1 slots have zero or the literal P4 here. A tagged second byte
// carries the six panel buttons while the first still identifies packed data.
static int slot_has_binding(const LlpInstance *s)
{
    return (s->reserved[1]&0xc0)==0x80;
}

static unsigned slot_buttons(const LlpInstance *s)
{
    return slot_has_binding(s) ? s->reserved[1]&63 : 0;
}

static void slot_set_buttons(LlpInstance *s,unsigned buttons)
{
    s->reserved[1]=0x80|buttons; // tagged zero is an explicit unassignment
}

static int llp_valid(const LlpPreset *p)
{
    if (p->scene >= 4 || p->parallel > 1 || p->latency > 5 || p->limit < 50 || p->limit > 90 ||
        p->gate_on > 1 || p->threshold >= GATE_THRESHOLDS || p->attack >= GATE_CHOICES ||
        p->release >= GATE_CHOICES || p->channel >= 16 || p->scene_cc > 127 ||
        (p->bpm<=1 ? p->usb_flags>1 : p->bpm<LLFX_MIN_BPM || p->bpm>LLFX_MAX_BPM || preset_clock_mode(p)>OC_ON)) return 0;
    for (unsigned i=0;i<8;++i) {
        const LlpMapping *m=&p->midi[i];
        if (!m->used) continue;
        if (m->used != 1 || m->cc > 127 || m->cc == p->scene_cc ||
            m->slot >= FX_SLOTS || m->control > FX_CONTROL_BITS) return 0;
        for (unsigned j=0;j<i;++j)
            if (p->midi[j].used && p->midi[j].cc==m->cc) return 0;
    }
    unsigned occupied = 0;
    for (unsigned i=0;i<FX_SLOTS;++i) {
        if (p->slot[i].name_char && (p->slot[i].name_char < 32 || p->slot[i].name_char > 126)) return 0;
        if (p->slot[i].count > (llp_packed(&p->slot[i]) ? FX_CONTROL_BITS : FX_LEGACY_PARAMS) || (p->parallel && i>=2 && p->slot[i].id)) return 0;
        if (p->slot[i].id) occupied |= 1u<<i;
    }
    for (unsigned scene=0;scene<LLP_SCENES;++scene)
        if (p->enabled[scene] & ~occupied) return 0;
    return 1;
}

// Read one copy, then replay its selection journal. Revisions are global:
// writes to other groups can separate successive records in this journal.
// LLP2 leaves 12 erased bytes between the snapshot CRC and the aligned
// journal. Older firmware skips this space and can still load every sound.
typedef struct {uint32_t colors, inverse; uint16_t clocks, clocks_inverse;} LlpColors;
_Static_assert(sizeof(LlpBank)+sizeof(LlpColors)<=LLP_LOG,"palette outside journal");

static unsigned llp_read_side(unsigned group, unsigned side, LlpBank *b, unsigned *next)
{
    unsigned addr = llp_address(group, side);
    if (llp_read(addr, &b->magic, 4)) return FX_IO;
    int old=b->magic==LLP1_MAGIC;
    if (!old && b->magic!=LLP_MAGIC) return FX_FORMAT;
    unsigned size=old ? LLP1_BANK_BYTES : sizeof *b;
    uint8_t *bytes=(uint8_t *)b;
    if (llp_read(addr+4,bytes+4,size-4)) return FX_IO;
    if (fx_u32(bytes+size-4)!=llp_crc(b,size)) return FX_FORMAT;
    if (old) {
        // Expand backwards in the RAM cache. The existing sector and its
        // journal remain usable until the next ordinary checkpoint.
        for (unsigned i=LLP_PER_GROUP;i--;) {
            LlpPreset preset;
            memcpy(&preset,bytes+16+i*LLP1_PRESET_BYTES,LLP1_PRESET_BYTES);
            memcpy(preset.scene_color,default_scene_colors,sizeof preset.scene_color);
            b->preset[i]=preset;
        }
        b->crc=0; // Recomputed at the next checkpoint.
    }
    if (!old) {
        LlpColors meta;
        if (llp_read(addr+size,&meta,sizeof meta)) return FX_IO;
        if (meta.colors==~meta.inverse && (meta.colors>>24)==0x43)
            for (unsigned i=0;i<LLP_PER_GROUP;++i)
                set_preset_color(&b->preset[i],(meta.colors>>(3*i))&7);
        if ((meta.clocks ^ meta.clocks_inverse)==0xffff)
            for (unsigned i=0;i<LLP_PER_GROUP;++i)
                set_preset_clock_mode(&b->preset[i],(meta.clocks>>(2*i))&3);
    }
    if (b->selected >= LLP_SLOTS ||
        !b->used || b->used >= (1u<<LLP_PER_GROUP)) return FX_FORMAT;
    for (unsigned i=0; i<LLP_PER_GROUP; ++i)
        if ((b->used & (1u<<i)) && !llp_valid(&b->preset[i])) return FX_FORMAT;
    *next = (size+15)&~15u;
    for (unsigned off=*next; off+sizeof(LlpCursor)<=STORE_PAYLOAD; off+=sizeof(LlpCursor)) {
        LlpCursor c;
        if (llp_read(addr+off, &c, sizeof c)) return FX_IO;
        if ((c.magic & c.generation & c.slot_scene & c.crc) == UINT32_MAX) break;
        *next = off+sizeof c;
        unsigned slot = c.slot_scene/4, index = slot%LLP_PER_GROUP;
        if (c.magic != LLP_CURSOR || c.crc != llp_crc(&c,sizeof c) || slot/LLP_PER_GROUP != group ||
            !(b->used & (1u<<index)) || (int32_t)(c.generation-b->generation)<=0) continue;
        b->generation = c.generation;
        b->selected = slot;
        b->preset[index].scene = c.slot_scene%4;
    }
    return FX_OK;
}

static void llp_remember(unsigned group, int side, unsigned offset)
{
    LlpGroup *g = &llp_groups[group];
    g->side = side;
    g->generation = llp_bank.generation;
    g->used = llp_bank.used;
    g->offset = offset;
    for (unsigned i=0; i<LLP_PER_GROUP; ++i) {
        g->color[i]=preset_color(&llp_bank.preset[i]);
        g->scene[i] = llp_bank.preset[i].scene;
        for (unsigned j=0; j<FX_SLOTS; ++j) g->name[i][j]=llp_bank.preset[i].slot[j].name_char;
    }
    llp_cached = group;
    if (llp_selected == LLP_SLOTS || (int32_t)(llp_bank.generation-llp_generation)>0) {
        llp_generation = llp_bank.generation;
        llp_selected = llp_bank.selected;
    }
}

static unsigned llp_mount(void)
{
    llp_ready = 0;
    llp_cached = -1;
    llp_selected = LLP_SLOTS;
    llp_generation = 0;
    memset(llp_groups, 0, sizeof llp_groups);
    memset(&llp_bank, 0, sizeof llp_bank);
    for (unsigned g=0; g<LLP_GROUPS; ++g) {
        llp_groups[g].side = -1;
        for (unsigned side=0; side<2; ++side) {
            LlpBank b;
            unsigned offset;
            unsigned rc = llp_read_side(g, side, &b, &offset);
            if (rc == FX_IO) return rc;
            if (rc || (llp_groups[g].side >= 0 &&
                       (int32_t)(b.generation-llp_groups[g].generation)<=0)) continue;
            llp_bank = b;
            llp_remember(g, side, offset);
        }
    }
    llp_ready = 1;
    return FX_OK;
}

// Only one eight-preset group occupies SRAM, independently of bank capacity.
static unsigned llp_cache(unsigned slot)
{
    if (slot >= LLP_SLOTS) return FX_BOUNDS;
    if (!llp_ready && llp_mount()) return FX_IO;
    int group = slot/LLP_PER_GROUP;
    if (llp_cached == group) return FX_OK;
    LlpGroup *g = &llp_groups[group];
    llp_cached = -1;
    if (g->side < 0) memset(&llp_bank, 0, sizeof llp_bank);
    else {
        unsigned offset;
        if (llp_read_side(group, g->side, &llp_bank, &offset) ||
            llp_bank.generation != g->generation) {
            llp_ready = 0;
            return FX_IO;
        }
    }
    llp_cached = group;
    return FX_OK;
}

// Verify body before sealing. A lost acknowledgement is resolved by remount.
static unsigned llp_seal(unsigned addr, const void *p, unsigned size)
{
    const uint8_t *bytes=p;
    uint8_t buf[128];
    if (llp_program(addr+4,bytes+4,size-4)) return FX_IO;
    for (unsigned i=4;i<size;) {
        unsigned n = size-i < sizeof buf ? size-i : sizeof buf;
        if (llp_read(addr+i,buf,n) || memcmp(buf,bytes+i,n)) return FX_IO;
        i+=n;
    }
    return llp_program(addr,bytes,4) || llp_read(addr,buf,4) || memcmp(buf,bytes,4) ? FX_IO : FX_OK;
}

static unsigned llp_checkpoint(LlpBank *b)
{
    unsigned group = llp_cached;
    int side = llp_groups[group].side == 0 ? 1 : 0;
    unsigned addr = llp_address(group, side);
    b->magic=LLP_MAGIC;
    b->generation=llp_generation+1;
    LlpColors meta={.colors=0x43000000};
    for (unsigned i=0;i<LLP_PER_GROUP;++i) {
        meta.colors|=preset_color(&b->preset[i])<<(3*i);
        meta.clocks|=preset_clock_mode(&b->preset[i])<<(2*i);
        set_preset_color(&b->preset[i],0);
        set_preset_clock_mode(&b->preset[i],OC_OFF);
    }
    meta.inverse=~meta.colors;
    meta.clocks_inverse=~meta.clocks;
    b->crc=llp_crc(b,sizeof *b);
    int failed=llp_erase(addr);
    if (!failed && (meta.clocks || meta.colors!=0x43000000)) {
        LlpColors verify;
        failed=llp_program(addr+sizeof *b,&meta,sizeof meta) ||
               llp_read(addr+sizeof *b,&verify,sizeof verify) || memcmp(&verify,&meta,sizeof meta);
    }
    if (!failed) failed=llp_seal(addr,b,sizeof *b)!=FX_OK;
    for (unsigned i=0;i<LLP_PER_GROUP;++i) {
        set_preset_color(&b->preset[i],(meta.colors>>(3*i))&7);
        set_preset_clock_mode(&b->preset[i],(meta.clocks>>(2*i))&3);
    }
    if (failed) {llp_ready=0; return FX_IO;}
    llp_bank=*b;
    llp_remember(group, side, LLP_LOG);
    return FX_OK;
}

static unsigned llp_write(unsigned slot, unsigned scene, const LlpPreset *replacement)
{
    unsigned rc = llp_cache(slot);
    if (rc) return rc;
    if (replacement && !llp_valid(replacement)) return FX_BOUNDS;
    unsigned index = slot%LLP_PER_GROUP;
    LlpGroup *g = &llp_groups[llp_cached];
    if (scene >= LLP_SCENES || (!replacement && !llp_exists(slot))) return FX_ORDER;
    if (!replacement && llp_selected==slot && llp_last_scene(slot)==scene) return FX_OK;
    if (!replacement && g->offset+sizeof(LlpCursor)<=STORE_PAYLOAD) {
        LlpCursor c = {LLP_CURSOR, llp_generation+1, slot*4+scene, 0};
        c.crc = llp_crc(&c, sizeof c);
        rc = llp_seal(llp_address(llp_cached, g->side)+g->offset, &c, sizeof c);
        if (!rc) {
            llp_bank.generation = c.generation;
            llp_bank.selected = slot;
            llp_bank.preset[index].scene = scene;
            llp_remember(llp_cached, g->side, g->offset+sizeof c);
        }
    } else {
        LlpBank b = llp_bank;
        b.used |= 1u<<index;
        b.selected = slot;
        if (replacement) b.preset[index] = *replacement;
        b.preset[index].scene = scene;
        rc = llp_checkpoint(&b);
    }
    if (rc) llp_ready = 0;
    return rc;
}
