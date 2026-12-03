// SPDX-License-Identifier: GPL-3.0-only
// One request and one replayable reply per subscribed peripheral link.
// Fragment header: little-endian u32 serial, u8 offset, u8 total, then body.
// Serial increases within the physical connection. Direction is implicit in the GATT operation.
// ATT callbacks run in the radio IRQ. Only foreground executes editor commands.
static struct {
    uint32_t generation, current, completed, touched;
    uint8_t received, total, reply_size, sent, running;
    volatile uint8_t pending, subscribed, decision, requested, bonded;
    uint8_t request[BT_EDITOR_REQUEST], reply[BT_EDITOR_REPLY];
} ed;

static void ed_reset(void)
{
    ++ed.generation;
    ed.current=ed.completed=ed.received=ed.total=ed.reply_size=ed.sent=0;
    ed.pending=ed.running=ed.subscribed=ed.requested=ed.bonded=ed.decision=0;
}

static void ed_subscribe(unsigned on)
{
    // CCC is subscription state. Permission and the replay watermark belong to the link.
    ed.subscribed=on;
    if (!on) {ed.received=ed.pending=0; ed.sent=ed.reply_size;}
}

static uint8_t ed_write(const uint8_t *p,unsigned n)
{
    if (!ed.subscribed || !ble_ll_encrypted() || ble_ll_central()) return 0x08;
    if (n<=6 || n>batt.mtu-3u || !p[5] || p[5]>sizeof ed.request ||
        p[4]+n-6u>p[5]) return ATT_ERR_VAL_LEN;
    uint32_t serial=ble_rd32(p);
    if (!serial) return ATT_ERR_PDU;
    if (serial==ed.completed || ed.pending || ed.running) {
        // While executing or replaying, only accept the identical fragments.
        int cached=serial==ed.completed && !ed.received && !ed.pending && !ed.running;
        int executing=serial==ed.current && (ed.pending || ed.running);
        if ((!cached && !executing) || p[5]!=ed.total || !ble_eq(ed.request+p[4],p+6,n-6))
            return 0x0e;
        if (cached && p[4]+n-6u==p[5]) ed.sent=0;
        return 0;
    }
    if (serial<=ed.completed || serial<ed.current) return 0x0e;
    if (serial!=ed.current && p[4]) return ATT_ERR_OFFSET;
    if (bt_receipt_ms()-ed.touched>3000) ed.received=0;
    if (!p[4]) {ed.current=serial; ed.received=0; ed.total=p[5];}
    if (p[4]!=ed.received || p[5]!=ed.total) return ATT_ERR_OFFSET;
    ble_cpy(ed.request+ed.received,p+6,n-6);
    ed.received+=n-6;
    ed.touched=bt_receipt_ms();
    if (ed.received==ed.total) ed.pending=1;
    return 0;
}

static void ed_notify(void)
{
    if (!ed.subscribed || !ble_ll_encrypted() || ed.sent>=ed.reply_size) return;
    unsigned n=ble_min(ed.reply_size-ed.sent,batt.mtu-9u);
    if (ble_ll_tx_room()<9u+n+BLE_ATT_RESERVE) return;
    batt.buf[0]=0x1b;
    ble_wr16(batt.buf+1,H_EDITOR_IO);
    for (unsigned i=0;i<4;++i) batt.buf[3+i]=ed.completed>>(8*i);
    batt.buf[7]=ed.sent;
    batt.buf[8]=ed.reply_size;
    ble_cpy(batt.buf+9,ed.reply+ed.sent,n);
    if (ble_ll_send(L2CAP_CID_ATT,batt.buf,9+n)) ed.sent+=n;
}
