// SPDX-License-Identifier: GPL-3.0-only
#include "radio.h"

#define BLE_DEVICE_NAME "COMPUTE-"
#define BLE_CENTRAL 1
#define BLE_ADV_INTERVAL 400u
#define BLE_SCAN_INTERVAL 160u
#define BLE_SCAN_WINDOW 16u
#define BLE_CENTRAL_INTERVAL 24u
#define BLE_CONN_MIN 12u
#define BLE_CONN_MAX 24u
#define BLE_HW_IRQ_PRIO 1u
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
#include "ble_stack.c"
#include "ble_vm.c"

enum { BT_QUEUE = 64 };
struct BtRx {
    uint32_t packet, ms, frame;
};
struct BtTx {
    uint32_t packet, ms;
};
static struct {
    struct BtRx rx[BT_QUEUE];
    struct BtTx tx[BT_QUEUE];
    volatile uint32_t rx_write, rx_read, tx_write, tx_read;
    volatile unsigned epoch;
    volatile uint8_t connected, ready, overflow, closing;
    uint8_t role, selected, retry, reconnect, user_scan;
    struct ble_scan_tab nearby;
    uint8_t listed[BLE_SCAN_N];
    unsigned count;
    struct ble_peer peer;
    struct ble_keys keys;
    uint32_t retry_at, age_at;
    uint32_t remote_ms, offset, arrival;
    uint16_t timestamp;
    uint8_t time_valid;
} link;

static uint32_t radio_clk, radio_enable;

static void bt_stream_reset(void)
{
    link.tx_read=link.tx_write;
    link.rx_read=link.rx_write;
    link.time_valid=0;
    link.overflow=0;
    ++link.epoch;
}

BLE_API void ble_app_state(void)
{
    unsigned connected=ble_connected(), ready=ble_midi_ready();
    if (connected!=link.connected || (link.ready && !ready)) bt_stream_reset();
    link.connected=connected;
    if (!connected) link.closing=0;
    link.ready=ready && !link.closing;
}

BLE_API void ble_app_bond(const uint8_t rand[8], uint16_t ediv, const uint8_t ltk[16])
{
    // The host retains its active bond in RAM for this radio session.
    (void)rand; (void)ediv; (void)ltk;
}

BLE_API void ble_app_peer_id(const uint8_t irk[16], const uint8_t addr[6], uint8_t random)
{
    (void)irk; (void)addr; (void)random;
}

BLE_API void ble_app_central_keys(const struct ble_keys *keys)
{
    link.keys=*keys;
    if (keys->has&BLE_KEYS_LTK) {
        ble_cpy(link.peer.ltk,keys->ltk,sizeof link.peer.ltk);
        ble_cpy(link.peer.rand,keys->rand,sizeof link.peer.rand);
        link.peer.ediv=keys->ediv;
        link.peer.bonded=1;
        if (keys->has&BLE_KEYS_AUTH) link.peer.sec|=BLE_PEER_AUTH;
    }
}

BLE_API int ble_app_midi_peek(uint32_t *packet, uint32_t *ms)
{
    if (!link.ready || link.tx_read==link.tx_write) return 0;
    BLE_BARRIER();
    struct BtTx event=link.tx[link.tx_read%BT_QUEUE];
    *packet=event.packet;
    *ms=event.ms;
    return 1;
}

BLE_API void ble_app_midi_pop(void)
{
    BLE_BARRIER();
    ++link.tx_read;
}

// Unwrap the peer's 13-bit clock and track the least delayed arrival.
// A burst in a single radio event retains the sender's spacing.
BLE_API void ble_app_midi_in(uint32_t packet, uint16_t ts, uint16_t last_ts)
{
    if (!link.role || link.closing || link.overflow) return;
    if (link.rx_write-link.rx_read==BT_QUEUE) {
        link.overflow=1;
        return;
    }
    uint32_t now=bt_receipt_ms();
    uint32_t age=(last_ts-ts)&8191u, elapsed=now-link.arrival;
    uint32_t delta=(ts-link.timestamp)&8191u;
    if (!link.time_valid || elapsed>=4000 || delta>=4000) {
        link.remote_ms=0;
        link.offset=now-age;
    } else {
        link.remote_ms+=delta;
        uint32_t proposed=now-age-link.remote_ms;
        if ((int32_t)(proposed-link.offset)<0 || (int32_t)(proposed-link.offset)>100)
            link.offset=proposed;
    }
    link.timestamp=ts;
    link.arrival=now;
    link.time_valid=1;
    struct BtRx *entry=&link.rx[link.rx_write%BT_QUEUE];
    *entry=(struct BtRx){packet,link.remote_ms+link.offset,bt_receipt_frame()};
    BLE_BARRIER();
    ++link.rx_write;
}

int bt_radio_receive(uint32_t *packet, uint32_t *ms, uint32_t *frame)
{
    fm1_ble_irqs_hold(1);
    if (link.overflow) bt_stream_reset();
    int have=link.rx_read!=link.rx_write;
    if (have) {
        struct BtRx entry=link.rx[link.rx_read++%BT_QUEUE];
        *packet=entry.packet;
        *ms=entry.ms;
        *frame=entry.frame;
    }
    fm1_ble_irqs_hold(0);
    return have;
}

int bt_radio_send(const uint8_t *bytes, unsigned n, uint32_t now)
{
    unsigned status=bytes[0], sysex=status==0xf0;
    unsigned count=sysex ? (n+2)/3 : 1;
    unsigned start=link.tx_write;
    if (!link.ready || count>BT_QUEUE-(start-link.tx_read)) return 0;
    unsigned epoch=link.epoch;
    for (unsigned i=0;i<count;++i) {
        unsigned left=n-3*i, size=left>3 ? 3 : left;
        uint32_t packet=sysex ? (left>3 ? 4 : 4+size) :
                        status<0xf0 ? status>>4 : status>=0xf8 ? 15 : n==1 ? 5 : n;
        for (unsigned j=0;j<size;++j) packet|=(uint32_t)bytes[3*i+j]<<(8*(1+j));
        link.tx[(start+i)%BT_QUEUE]=(struct BtTx){packet,now};
    }
    fm1_ble_irqs_hold(1);
    int sent=link.ready && epoch==link.epoch;
    if (sent) {
        BLE_BARRIER();
        link.tx_write=start+count;
    }
    fm1_ble_irqs_hold(0);
    return sent;
}

struct BtVm {
    int (*read)(uint32_t, void *, uint32_t);
    uint32_t base;
};

static int bt_vm_read(void *context,uint32_t off,uint8_t *out,uint32_t n)
{
    struct BtVm *vm=context;
    if (off<BLE_VM_HW || off+n>BLE_VM_HW+BLE_VM_HW_SIZE) return -1;
    return vm->read(vm->base+off-BLE_VM_HW,out,n);
}

int bt_radio_start(unsigned role,int (*read_flash)(uint32_t,void *,uint32_t))
{
    // Black Box and FM-1 have different VM offsets. Only read the
    // factory areas, leaving COMPUTE's LLP and library out of the scan.
    const uint32_t vm_areas[]={0xbd000u,0xbc000u,BLE_VM_HW,BLE_VM_HW2};
    struct ble_rf_trims trims;
    struct ble_vm_info info;
    struct BtVm vm={read_flash,0};
    unsigned found=0;
    for (unsigned i=0;i<sizeof vm_areas/sizeof *vm_areas && !found;++i) {
        vm.base=vm_areas[i];
        found=ble_vm_scan(bt_vm_read,&vm,&info,&trims,0,0);
    }
    if (!found) return BT_NO_TRIMS;

    uint8_t addr[6];
    uint32_t hash=2166136261u;
    for (unsigned i=0;i<sizeof trims.x187;++i) hash=(hash^trims.x187[i])*16777619u;
    for (unsigned i=0;i<4;++i) addr[i]=hash>>(8*i);
    addr[4]=trims.x106[0];
    addr[5]=0xc0|(trims.x106[1]&63);

    // BLERAM is NOLOAD. Start from known state only when the user
    // enables a role, including after a prior warm reset.
    extern uint8_t _ble_radio_start[], _ble_radio_end[];
    ble_zero(_ble_radio_start,(uintptr_t)_ble_radio_end-(uintptr_t)_ble_radio_start);
    link.role=role;
    ble_hw_wl82_attach();
    ble_init(addr,1);
    radio_clk=FM1_CLK_CON1_BT;
    radio_enable=FM1_WL_BTEN;
    fm1_ble_rf_stat=(typeof(fm1_ble_rf_stat)){0};
    ble_hw_wl82_start(&trims);
    if (fm1_ble_rf_stat.bbp_timeouts || fm1_ble_rf_stat.spi_timeouts || fm1_ble_rf_stat.bad_op ||
        FM1_BT_BB_BASE!=(uint32_t)(uintptr_t)&bb || FM1_BT_BB_END!=(uint32_t)(uintptr_t)&bb+sizeof bb ||
        FM1_BT_PLL_TBL!=(uint32_t)(uintptr_t)fm1_ble_pll_tbl) {
        bt_radio_stop();
        return BT_RF_ERROR;
    }
    ble_ll_scan(role==BT_CENTRAL);
    if (role==BT_PERIPHERAL) ble_enable(1);
    fm1_ble_irqs_hold(0);
    return BT_OK;
}

void bt_radio_stop(void)
{
    fm1_ble_irqs_hold(1);
    ble_enable(0);
    if (ble_connected()) ll_close(0x16);
    FM1_BLE_IEN=0;
    FM1_BLE_G2EN=0;
    FM1_BLE_IACK=0x101u;
    FM1_BLE_CON=0;
    FM1_BT_BLE_EN&=~1u;
    fm1_ble_sync();
    FM1_BT_BB_BASE=0;
    FM1_BT_BB_END=0;
    FM1_BT_PLL_TBL=0;
    FM1_WL_BTEN=radio_enable;
    FM1_CLK_CON1_BT=(FM1_CLK_CON1_BT&~(3u<<14))|(radio_clk&(3u<<14));
    rfs=0;
    link.role=link.ready=link.connected=link.closing=link.selected=link.retry=0;
    bt_stream_reset();
}

void bt_radio_drop(void)
{
    fm1_ble_irqs_hold(1);
    link.selected=link.retry=link.user_scan=0;
    if (link.connected) {
        link.closing=1;
        link.ready=0;
        bt_stream_reset();
    }
    if (link.role==BT_CENTRAL) ble_central_cancel();
    else if (ble_connected()) ble_ll_disconnect(0x13);
    fm1_ble_irqs_hold(0);
}

void bt_radio_scan(void)
{
    bt_radio_drop();
    ble_scan_clear(&link.nearby);
    link.count=0;
    link.user_scan=1;
    fm1_ble_irqs_hold(1);
    ble_enable(1);
    fm1_ble_irqs_hold(0);
}

void bt_radio_end_scan(void) { link.user_scan=0; }

static void bt_connect(uint32_t now)
{
    fm1_ble_irqs_hold(1);
    if (link.retry && ble_central_state()==BLE_CS_IDLE &&
        ble_central_fail()==BLE_CF_KEY) link.peer.bonded=0;
    ble_enable(1);
    if (ble_central_connect(&link.peer)) link.retry=1;
    link.retry_at=now+1500;
    fm1_ble_irqs_hold(0);
}

void bt_radio_connect(const BtDevice *device,unsigned reconnect)
{
    if (!device->valid || link.role!=BT_CENTRAL) return;
    int same=link.peer.addr_rand==device->random && ble_eq(link.peer.addr,device->addr,6);
    bt_radio_drop();
    if (!same) {
        ble_zero((uint8_t *)&link.peer,sizeof link.peer);
        ble_zero((uint8_t *)&link.keys,sizeof link.keys);
    }
    ble_cpy(link.peer.addr,device->addr,6);
    link.peer.addr_rand=device->random;
    link.selected=1;
    link.reconnect=reconnect!=0;
    bt_connect(bt_receipt_ms());
}

void bt_radio_auto(unsigned reconnect) { link.reconnect=reconnect!=0; }

void bt_radio_forget(void)
{
    bt_radio_drop();
    fm1_ble_irqs_hold(1);
    ble_zero((uint8_t *)&bhs_key,sizeof bhs_key);
    ble_zero((uint8_t *)&link.peer,sizeof link.peer);
    ble_zero((uint8_t *)&link.keys,sizeof link.keys);
    fm1_ble_irqs_hold(0);
}

int bt_radio_choice(unsigned index,BtDevice *device)
{
    if (index>=link.count) return 0;
    const struct ble_found *found=&link.nearby.e[link.listed[index]];
    ble_cpy(device->addr,found->addr,6);
    device->random=found->addr_rand;
    device->valid=1;
    char address[13];
    const char *name=bt_radio_name(index,address);
    unsigned n=0;
    for (;n<sizeof device->name-1 && name[n];++n) device->name[n]=name[n];
    device->name[n]=0;
    return 1;
}

int bt_radio_busy(void) { return link.connected || ble_central_state()!=BLE_CS_IDLE; }
const char *bt_radio_local_name(void) { return bgap.s; }

static int bt_chocolate(const struct ble_ad *ad)
{
    static const char *const names[]={"FOOTCTRL","CHOCOLATE"};
    for (unsigned n=0;n<2;++n) {
        unsigned size=n ? 9 : 8;
        for (unsigned i=0;i+size<=ad->name_len;++i) {
            unsigned k=0;
            while (k<size && (ad->name[i+k]&~32u)==(unsigned)names[n][k]) ++k;
            if (k==size) return 1;
        }
    }
    return 0;
}

static void bt_scan_report(uint8_t *pdu,unsigned n,uint16_t rssi,uint32_t now)
{
    if (n<8 || n>39 || pdu[1]+2u!=n) return;
    ble_scan_add(&link.nearby,pdu,n,rssi,now);
    struct ble_ad ad;
    ble_ad_parse(pdu+8,n-8,&ad);
    if (!ad.midi && bt_chocolate(&ad)) {
        // Some Chocolate firmware omits the service UUID from advertising.
        // Optimist's ATT discovery still requires the actual MIDI service.
        for (unsigned i=0;i<BLE_SCAN_N;++i) {
            struct ble_found *d=&link.nearby.e[i];
            if (d->used && d->addr_rand==(pdu[0]>>6&1) && ble_eq(d->addr,pdu+2,6) && !d->midi) {
                d->midi=1;
                d->kind=BLE_KIND_MIDI;
                ++link.nearby.gen;
            }
        }
    }
}

void bt_radio_poll(uint32_t now)
{
    if (link.role!=BT_CENTRAL) return;
    if (ble_ll_scanning() && !link.user_scan && !(link.selected && link.reconnect)) {
        fm1_ble_irqs_hold(1);
        ble_enable(0);
        fm1_ble_irqs_hold(0);
        return;
    }
    if (ble_ll_scanning()) {
        uint8_t pdu[39];
        uint16_t rssi;
        for (unsigned i=0,n;i<4 && (n=ble_ll_scan_take(pdu,&rssi));++i)
            bt_scan_report(pdu,n,rssi,now);
        if (now-link.age_at>=1000) {
            ble_scan_age(&link.nearby,now);
            link.age_at=now;
        }
        link.count=ble_scan_list(&link.nearby,link.listed);
    }
    if (link.selected && link.reconnect && ble_central_state()==BLE_CS_IDLE && (int32_t)(now-link.retry_at)>=0) {
        unsigned fail=ble_central_fail();
        if (fail==BLE_CF_NO_MIDI || fail==BLE_CF_AUTH) {
            link.selected=0;
        } else {
            if (fail==BLE_CF_NEED_MITM) {
                link.peer.sec|=BLE_PEER_MITM;
                link.peer.bonded=0;
            }
            if (link.keys.has&BLE_KEYS_ID) {
                for (unsigned i=0;i<link.count;++i) {
                    const struct ble_found *d=&link.nearby.e[link.listed[i]];
                    if (d->addr_rand && ble_rpa_resolve(link.keys.irk,d->addr)) {
                        ble_cpy(link.peer.addr,d->addr,6);
                        link.peer.addr_rand=1;
                        break;
                    }
                }
            }
            bt_connect(now);
        }
    }
}

const char *bt_radio_status(void)
{
    if (link.closing) return "Disconnecting";
    if (link.role==BT_PERIPHERAL) return link.ready ? "MIDI connected" : link.connected ? "Connected" : "Advertising";
    if (ble_central_pairing()) return "Pairing";
    switch (ble_central_state()) {
    case BLE_CS_READY: return "MIDI connected";
    case BLE_CS_SETUP: return "Finding MIDI service";
    case BLE_CS_CONNECTING: return "Connecting";
    }
    if (link.selected && link.reconnect) return "Reconnecting";
    switch (ble_central_fail()) {
    case BLE_CF_NO_MIDI: return "No MIDI service";
    case BLE_CF_AUTH: return "Pairing failed";
    default: return ble_ll_scanning() ? "Scanning" : "Idle";
    }
}

unsigned bt_radio_count(void) { return link.count; }

const char *bt_radio_name(unsigned index,char address[13])
{
    if (index>=link.count) return "";
    const struct ble_found *device=&link.nearby.e[link.listed[index]];
    if (device->name[0]) return device->name;
    static const char hex[]="0123456789ABCDEF";
    for (unsigned i=0;i<6;++i) {
        uint8_t byte=device->addr[5-i];
        address[2*i]=hex[byte>>4];
        address[2*i+1]=hex[byte&15];
    }
    address[12]=0;
    return address;
}

int bt_radio_ready(void) { return link.ready; }
unsigned bt_radio_epoch(void) { return link.epoch; }
uint32_t bt_radio_passkey(void) { return ble_central_passkey(); }
