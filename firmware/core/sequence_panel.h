// SPDX-License-Identifier: GPL-3.0-only
// One foreground transaction belongs to one live instance and preset generation.
enum { SEQ_SELECT, SEQ_VALUE, SEQ_MENU, SEQ_LENGTH };
enum { SEQ_SAVE, SEQ_DISCARD, SEQ_CANCEL, SEQ_STEPS };
static unsigned preset_epoch;
typedef struct { uint8_t ref; uint16_t before, last; } SeqField;
static struct {
    FxInstance *inst;
    uint32_t epoch, crc;
    unsigned cursor, mode, action, resume, capacity, length, factory;
    SeqField fields[34]; // steps, then length and factory selector
} seq __attribute__((section(".noinit")));

static int seq_panel_visible(const FxInstance *inst,unsigned field)
{
    return fx_field_visible(inst,field) && fx_step_index(inst,field)<=0;
}

static void seq_open(FxInstance *inst)
{
    memset(&seq,0,sizeof seq);
    seq.inst=inst;
    seq.epoch=preset_epoch;
    seq.crc=inst->crc;
    seq.capacity=fx_seq_capacity(inst);
    for (unsigned i=0;i<seq.capacity+2;++i) {
        SeqField *f=&seq.fields[i];
        f->ref=i<seq.capacity ? fx_seq_ref(inst,4+i) :
               i==seq.capacity ? fx_seq_length_ref(inst) : fx_seq_ref(inst,0);
        if (f->ref) f->before=f->last=fx_get(inst,f->ref-1);
    }
    page=SEQUENCE_VIEW;
    panel_dirty=1;
}

static void seq_exit(void)
{
    seq.inst=NULL;
    page=FX_VIEW;
    if (!fx_live.slot[fx_selected]) panel_home();
    panel_dirty=1;
}

// A remote step written after promotion owns its CUSTOM context too.
// Retain the audible factory row as the rollback baseline for other cells.
static void seq_keep_custom(void)
{
    if (!seq.factory) return;
    unsigned pattern=seq.factory-1;
    const uint8_t *p=seq.inst->image;
    const int8_t *row=(const int8_t *)(fx_payload(p)+fx_u16(p+28))+pattern*16;
    for (unsigned i=0;i<seq.capacity;++i) seq.fields[i].before=24+row[i];
    seq.fields[seq.capacity+1].before=4;
    seq.factory=0;
}

static void seq_external(FxInstance *inst,unsigned field)
{
    if (page!=SEQUENCE_VIEW || inst!=seq.inst || seq.epoch!=preset_epoch) return;
    for (unsigned i=0;i<seq.capacity+2;++i) {
        SeqField *f=&seq.fields[i];
        if (f->ref!=field+1) continue;
        if (i<seq.capacity) seq_keep_custom();
        if (i==seq.capacity+1) seq_keep_custom();
        f->before=f->last=fx_get(inst,field);
        break;
    }
}

static int seq_current(void)
{
    FxInstance *inst=fx_live.slot[fx_selected];
    if (!inst || inst!=seq.inst || preset_epoch!=seq.epoch || inst->crc!=seq.crc ||
        !fx_field_visible(inst,fx_field)) {seq_exit(); return 0;}
    for (unsigned i=0;i<seq.capacity+2;++i) {
        SeqField *f=&seq.fields[i];
        if (f->ref && fx_get(inst,f->ref-1)!=f->last) seq_external(inst,f->ref-1);
    }
    SeqField *len=&seq.fields[seq.capacity];
    seq.length=len->ref ? len->last : seq.capacity;
    if (seq.length<2) seq.length=2;
    if (seq.length>seq.capacity) seq.length=seq.capacity;
    if (seq.cursor>=seq.length) seq.cursor=seq.length-1;
    return 1;
}

static void seq_menu(void)
{
    if (!seq_current()) return;
    if (seq.mode<=SEQ_VALUE) seq.resume=seq.mode;
    seq.mode=SEQ_MENU;
    seq.action=SEQ_CANCEL;
    panel_dirty=1;
}

static void seq_back(void)
{
    if (!seq_current()) return;
    for (unsigned i=0;i<seq.capacity+2;++i)
        if (seq.fields[i].last!=seq.fields[i].before) {seq_menu(); return;}
    seq_exit();
}

static void seq_click(void)
{
    if (!seq_current()) return;
    if (seq.mode==SEQ_LENGTH) seq.mode=SEQ_MENU;
    else if (seq.mode!=SEQ_MENU) seq.mode^=1;
    else if (seq.action==SEQ_CANCEL) seq.mode=seq.resume;
    else if (seq.action==SEQ_STEPS) seq.mode=SEQ_LENGTH;
    else {
        if (seq.action==SEQ_DISCARD) {
            fm1_irq_off();
            for (unsigned i=0;i<seq.capacity+2;++i) {
                SeqField *f=&seq.fields[i];
                if (f->before!=f->last) fx_put(seq.inst->image,seq.inst->value,f->ref-1,f->before);
            }
            fm1_irq_on();
        }
        seq_exit();
    }
    panel_dirty=1;
}

static void seq_next_page(void)
{
    if (!seq_current() || seq.mode>=SEQ_MENU) return;
    seq.cursor=(seq.cursor/8+1)%((seq.length+7)/8)*8+seq.cursor%8;
    if (seq.cursor>=seq.length) seq.cursor=seq.length-1;
    panel_dirty=1;
}

static void seq_turn(int delta)
{
    if (!seq_current()) return;
    panel_dirty=1;
    if (seq.mode==SEQ_SELECT) {seq.cursor=wrapped(seq.cursor,delta,seq.length); return;}
    if (seq.mode==SEQ_MENU) {
        seq.action=wrapped(seq.action,delta,seq.fields[seq.capacity].ref ? 4 : 3);
        return;
    }
    SeqField *f=&seq.fields[seq.mode==SEQ_LENGTH ? seq.capacity : seq.cursor];
    unsigned field=f->ref-1;
    const uint8_t *rule=fx_ui_rule(seq.inst,field,0);
    if (rule && (!rule[2] || !fx_meta_condition(seq.inst,rule[2],rule[3],fx_u16(rule+4)))) return;
    FxControl c=fx_view_control(seq.inst,field);
    int current=fx_display_value(seq.inst,field);
    int next=current+delta*(int)c.step;
    if (next<(int)c.min) next=c.min;
    if (next>(int)c.max) next=c.max;
    if (next==current) return;
    SeqField *bank=&seq.fields[seq.capacity+1];
    if (seq.mode==SEQ_VALUE && bank->ref && bank->last<4) {
        seq.factory=bank->last+1;
        fm1_irq_off();
        fx_copy_factory(seq.inst);
        fx_put(seq.inst->image,seq.inst->value,field,next);
        fm1_irq_on();
        for (unsigned i=0;i<seq.capacity;++i)
            seq.fields[i].last=fx_get(seq.inst,seq.fields[i].ref-1);
        bank->last=4;
    } else {
        fm1_irq_off();
        fx_put(seq.inst->image,seq.inst->value,field,next);
        fm1_irq_on();
    }
    f->last=next;
}
