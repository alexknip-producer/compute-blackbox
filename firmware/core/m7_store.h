// SPDX-License-Identifier: GPL-3.0-only
// Little-endian LLP1. Array index identifies an instance, including duplicate IDs.
enum { LLP_SLOTS = 8, LLP_SCENES = 4, LLP_MAGIC = 0x31504c4c, LLP_CURSOR = 0x31525543 };
typedef struct {
    uint32_t id;
    uint16_t parameter[FX_PARAMS];
    uint8_t count, reserved[3];
} LlpInstance;
typedef struct { uint8_t used, cc, slot, control; } LlpMapping;
typedef struct {
    LlpMapping midi[8];
    LlpInstance slot[FX_SLOTS];
    uint16_t enabled[LLP_SCENES];
    uint8_t scene, parallel, latency, limit;
    uint8_t gate_on, threshold, attack, release;
    uint8_t channel, scene_cc, send_gated, reamp;
} LlpPreset;
typedef struct {
    uint32_t magic, generation, used, selected;
    LlpPreset preset[LLP_SLOTS];
    uint32_t crc;
} LlpBank;
typedef struct { uint32_t magic, generation, slot_scene, crc; } LlpCursor;
enum { LLP_LOG = (sizeof(LlpBank)+15)&~15u };
_Static_assert(sizeof(LlpInstance)==24 && sizeof(LlpPreset)==436 &&
               LLP_LOG+sizeof(LlpCursor)<=STORE_PAYLOAD,"LLP1 layout");
// Explicitly initialized on mount (NOLOAD on the board).
static LlpBank llp_bank __attribute__((section(".fx_states")));
static int llp_side = -1, llp_ready;
static unsigned llp_offset;
static int llp_read(unsigned addr, void *p, unsigned n);
static int llp_program(unsigned addr, const void *p, unsigned n);
static int llp_erase(unsigned addr);

static unsigned llp_crc(const void *p, unsigned n)
{
    return ota_crc16((const uint8_t *)p+4,n-8,0);
}

static int llp_valid(const LlpPreset *p)
{
    if (p->scene >= 4 || p->parallel > 1 || p->latency > 5 || p->limit < 50 || p->limit > 90 ||
        p->gate_on > 1 || p->threshold >= GATE_THRESHOLDS || p->attack >= GATE_CHOICES ||
        p->release >= GATE_CHOICES || p->channel >= 16 || p->scene_cc > 127 ||
        p->send_gated > 1 || p->reamp > 1) return 0;
    for (unsigned i=0;i<8;++i) {
        const LlpMapping *m=&p->midi[i];
        if (!m->used) continue;
        if (m->used != 1 || m->cc > 127 || m->cc == p->scene_cc ||
            m->slot >= FX_SLOTS || m->control > FX_PARAMS) return 0;
        for (unsigned j=0;j<i;++j)
            if (p->midi[j].used && p->midi[j].cc==m->cc) return 0;
    }
    unsigned occupied = 0;
    for (unsigned i=0;i<FX_SLOTS;++i) {
        if (p->slot[i].count > FX_PARAMS || (p->parallel && i>=2 && p->slot[i].id)) return 0;
        if (p->slot[i].id) occupied |= 1u<<i;
    }
    for (unsigned scene=0;scene<LLP_SCENES;++scene)
        if (p->enabled[scene] & ~occupied) return 0;
    return 1;
}

static unsigned llp_mount(void)
{
    llp_ready = 0;
    llp_side = -1;
    memset(&llp_bank,0,sizeof llp_bank);
    for (unsigned side=0;side<2;++side) {
        LlpBank b;
        unsigned addr = LLP_LO + side*M6_SECTOR;
        if (llp_read(addr,&b,sizeof b)) return FX_IO;
        if (b.magic != LLP_MAGIC || b.crc != llp_crc(&b,sizeof b) || b.selected >= LLP_SLOTS ||
            b.used >= (1u<<LLP_SLOTS) || !(b.used & (1u<<b.selected))) continue;
        unsigned i=0;
        while (i<LLP_SLOTS && (!(b.used & (1u<<i)) || llp_valid(&b.preset[i]))) ++i;
        if (i != LLP_SLOTS) continue;
        unsigned next = LLP_LOG;
        for (unsigned off=LLP_LOG;off+sizeof(LlpCursor)<=STORE_PAYLOAD;off+=sizeof(LlpCursor)) {
            LlpCursor c;
            if (llp_read(addr+off,&c,sizeof c)) return FX_IO;
            if ((c.magic & c.generation & c.slot_scene & c.crc)==UINT32_MAX) break;
            next = off+sizeof c; // Never reuse a torn record.
            unsigned slot = c.slot_scene/4;
            if (c.magic != LLP_CURSOR || c.crc != llp_crc(&c,sizeof c) || slot>=LLP_SLOTS ||
                !(b.used & (1u<<slot)) || c.generation != b.generation+1) continue;
            b.generation = c.generation;
            b.selected = slot;
            b.preset[slot].scene = c.slot_scene%4;
        }
        if (llp_side < 0 || (int32_t)(b.generation-llp_bank.generation)>0) {
            llp_side = side;
            llp_bank = b;
            llp_offset = next;
        }
    }
    llp_ready = 1;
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
    int side=llp_side==0 ? 1 : 0;
    unsigned addr=LLP_LO+side*M6_SECTOR;
    b->magic=LLP_MAGIC;
    b->generation=llp_bank.generation+1;
    b->crc=llp_crc(b,sizeof *b);
    if (llp_erase(addr) || llp_seal(addr,b,sizeof *b)) {
        llp_ready=0;
        return FX_IO;
    }
    llp_bank=*b;
    llp_side=side;
    llp_offset=LLP_LOG;
    return FX_OK;
}

static unsigned llp_write(unsigned slot, unsigned scene, const LlpPreset *replacement)
{
    if (!llp_ready && llp_mount()) return FX_IO;
    if (replacement && !llp_valid(replacement)) return FX_BOUNDS;
    if (slot >= LLP_SLOTS || scene >= 4 ||
        (!replacement && !(llp_bank.used & (1u<<slot)))) return FX_ORDER;
    if (!replacement && llp_bank.selected==slot && llp_bank.preset[slot].scene==scene) return FX_OK;
    unsigned rc;
    if (!replacement && llp_offset+sizeof(LlpCursor)<=STORE_PAYLOAD) {
        LlpCursor c = {LLP_CURSOR,llp_bank.generation+1,slot*4+scene,0};
        c.crc=llp_crc(&c,sizeof c);
        rc=llp_seal(LLP_LO+llp_side*M6_SECTOR+llp_offset,&c,sizeof c);
        if (!rc) {
            llp_offset+=sizeof c;
            llp_bank.generation=c.generation;
            llp_bank.selected=slot;
            llp_bank.preset[slot].scene=scene;
        }
    } else {
        LlpBank b=llp_bank;
        b.used|=1u<<slot;
        b.selected=slot;
        if (replacement) b.preset[slot]=*replacement;
        b.preset[slot].scene=scene;
        rc=llp_checkpoint(&b);
    }
    if (rc) llp_ready=0;
    return rc;
}
