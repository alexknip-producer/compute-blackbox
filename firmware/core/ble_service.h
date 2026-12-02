// SPDX-License-Identifier: GPL-3.0-only
#include "../ble/radio.h"

typedef struct {
    uint32_t tag;
    uint8_t enabled, role, reconnect, reserved;
    BtDevice device;
    uint32_t crc;
} BtSettings;

enum { BT_SETTINGS_TAG=0x39544542u };
static const BtSettings bt_defaults={.role=BT_PERIPHERAL,.reconnect=1};

static struct {
    unsigned epoch, menu, choosing, flash_next;
    BtSettings settings, saved;
    BtDevice shown_device;
    uint32_t redraw_at;
    uint8_t mode, sending, sx_size, failure;
    uint8_t sx[LLFX_MIDI_MAX_BYTES];
} bt __attribute__((section(".ble.core")));
static volatile uint32_t bt_active_cookie __attribute__((section(".noinit")));
#ifndef BT_COOKIE_SYNC
#define BT_COOKIE_SYNC() __asm__ volatile("csync" ::: "memory")
#endif
#define BT_ACTIVE_COOKIE 0x424c4539u

static int ota_fread(uint32_t off, void *p, uint32_t n);
static void bt_settings_load(void);
static int bt_settings_save(void);
static int bt_factory_reset(void);
static void bt_menu_turn(int step);
static void bt_menu_apply(void);
static const char *llp_message;

uint32_t bt_receipt_ms(void) { return usb_ms; }
uint32_t bt_receipt_frame(void) { return clock_frame; }

static int bt_send(const uint8_t *bytes,unsigned n)
{
    return bt_radio_send(bytes,n,midi_now);
}

static void bt_reset_stream(void)
{
    midi_register(LLFX_MIDI_BLE,0);
    midi_disconnect(LLFX_MIDI_BLE);
    bt.sending=0;
    bt.sx_size=0;
}

static void bt_stop(void)
{
    if (!bt.mode) return;
    bt_radio_stop();
    bt_reset_stream();
    bt.mode=BT_OFF;
    bt.choosing=bt.menu=0;
    bt.shown_device.valid=0;
    bt_active_cookie=0;
}

static void bt_set(unsigned mode)
{
    if (mode==bt.mode) return;
    bt_stop();
    bt.failure=0;
    if (!mode) return;
    // VM raw reads take XIP offline. The RF crystal ramp also requires CPU1
    // parked in SRAM. Reuse the bounded foreground pause and the original DMA.
    int previous=store_pause_audio();
    if (previous==-2) { bt.failure=BT_AUDIO; bt_radio_latch(BT_AUDIO); return; }
    bt_active_cookie=BT_ACTIVE_COOKIE;
    BT_COOKIE_SYNC();
    int result=bt_radio_start(mode,ota_fread);
    if (!store_resume_audio(previous)) {
        if (!result) { bt_radio_stop(); result=BT_AUDIO; }
    }
    if (result) {
        bt_radio_latch(result);
        bt_active_cookie=0;
        bt.failure=result;
        bt.choosing=bt.menu=0;
        bt.shown_device.valid=0;
        return;
    }
    bt.mode=mode;
    bt.epoch=bt_radio_epoch();
}

static const char *bt_status(void)
{
    if (bt.mode) return bt_radio_status();
    static const char *const errors[]={
        "OFF","E01 VM trims","E02 VM read","E03 VM187 CRC","E04 RF clock",
        "E05 BBP timeout","E06 RF SPI timeout","E07 RF opcode","E08 DMA memory",
        "E09 PLL pointer","E10 BB base","E11 BB end","E12 BB enable",
        "E13 radio reset","E14 audio transition","E15 radio stalled","E16 RF timer"
    };
    return bt.failure<sizeof errors/sizeof *errors ? errors[bt.failure] : "Unknown RF code";
}

static void bt_midi_input(uint32_t packet,uint32_t ms,uint32_t frame)
{
    unsigned cin=packet&15, status=packet>>8&255;
    LlfxMidiEvent event={.frame=frame,.source=LLFX_MIDI_BLE,.port=0};
    if (cin>=4 && cin<=7 && status!=0xf6) {
        unsigned n=cin==4 ? 3 : cin-4;
        if (status==0xf0) bt.sx_size=0;
        else if (!bt.sx_size) return;
        if (bt.sx_size+n>sizeof bt.sx) {
            bt.sx_size=0;
            return;
        }
        for (unsigned i=0;i<n;++i) bt.sx[bt.sx_size++]=(uint8_t)(packet>>(8+8*i));
        if (cin==4) return;
        event.length=bt.sx_size;
        memcpy(event.bytes,bt.sx,bt.sx_size);
        bt.sx_size=0;
    } else {
        event.length=midi_message_size(status);
        if (!event.length) return;
        for (unsigned i=0;i<event.length;++i) event.bytes[i]=(uint8_t)(packet>>(8+8*i));
    }
    midi_ingest(&event,ms,usb_ms);
}

static void bt_sync_stream(void)
{
    unsigned epoch=bt_radio_epoch();
    if (epoch!=bt.epoch) {
        bt_reset_stream();
        bt.epoch=epoch;
    }
    int ready=bt_radio_ready();
    if (ready!=bt.sending) {
        midi_register(LLFX_MIDI_BLE,ready ? bt_send : 0);
        bt.sending=ready;
    }
}

static void bt_service(void)
{
    unsigned fault=bt_radio_health();
    if (fault) {
        bt_stop();
        bt_radio_latch(fault);
        bt.failure=fault;
        bt.settings.enabled=0;
        bt_settings_save();
        panel_dirty=1;
        return;
    }
    bt_radio_poll(usb_ms);
    bt_sync_stream();
    for (unsigned i=0;i<16;++i) {
        uint32_t packet,ms,frame;
        int have=bt_radio_receive(&packet,&ms,&frame);
        bt_sync_stream();
        if (!have) break;
        bt_midi_input(packet,ms,frame);
    }
    if (page==BT_VIEW && usb_ms-bt.redraw_at>=250) {
        bt.redraw_at=usb_ms;
        panel_dirty=1;
    }
}

enum { BT_SWITCH, BT_ROLE, BT_NAME, BT_STATUS, BT_SCAN, BT_CONNECT, BT_AUTO, BT_FORGET };

static unsigned bt_menu_count(void)
{
    if (!bt.mode) return 1;
    if (bt.choosing && bt.mode==BT_CENTRAL) return 1+bt_radio_count();
    if (bt.mode==BT_CENTRAL) return 8;
    return bt_radio_busy() ? 5 : 4;
}

static unsigned bt_menu_item(unsigned i)
{
    return bt.mode==BT_PERIPHERAL && i==4 ? BT_CONNECT : i;
}

static const char *bt_menu_label(unsigned item)
{
    static const char *const labels[]={"Bluetooth","Mode","Device name","Connection status",
                                       "Scan devices","Connect","Auto reconnect","Forget device"};
    if (item>=sizeof labels/sizeof *labels) return "";
    return item==BT_CONNECT && bt_radio_busy() ? "Disconnect" : labels[item];
}

static const char *bt_menu_value(unsigned item)
{
    switch (item) {
    case BT_SWITCH: return bt.mode ? "ON" : "OFF";
    case BT_ROLE: return bt.settings.role==BT_CENTRAL ? "Central" : "Peripheral";
    case BT_NAME: return bt.mode==BT_PERIPHERAL ? bt_radio_local_name() :
                         bt.settings.device.valid ? bt.settings.device.name : "None selected";
    case BT_STATUS: return bt_status();
    case BT_AUTO: return bt.settings.reconnect ? "ON" : "OFF";
    default: return "";
    }
}

static const char *bt_passkey(char address[13])
{
    if (bt.mode!=BT_CENTRAL) return "";
    uint32_t key=bt_radio_passkey();
    if (key>999999) return "";
    memcpy(address,"PIN ",4);
    address[10]=0;
    for (unsigned i=10;i>4;key/=10) address[--i]='0'+key%10;
    return address;
}

static void bt_open_role(void)
{
    bt_set(bt.settings.role);
    bt.settings.enabled=bt.mode!=BT_OFF;
    if (bt.mode==BT_CENTRAL && bt.settings.reconnect)
        bt_radio_connect(&bt.settings.device,1);
}

static void bt_menu_turn(int step)
{
    bt.menu=wrapped(bt.menu,step,bt_menu_count());
    bt.shown_device.valid=0;
    panel_dirty=1;
}

static void bt_menu_apply(void)
{
    int save=0;
    llp_message=0;
    if (!bt.mode) bt.choosing=bt.menu=0;
    if (bt.menu>=bt_menu_count()) bt.menu=0;
    if (bt.choosing) {
        if (bt.menu && bt.shown_device.valid) {
            bt.settings.device=bt.shown_device;
            bt_radio_connect(&bt.settings.device,bt.settings.reconnect);
            save=1;
        }
        bt_radio_end_scan();
        bt.choosing=0;
        bt.menu=BT_SCAN;
    } else {
        switch (bt_menu_item(bt.menu)) {
        case BT_SWITCH:
            if (bt.mode) {bt_stop(); bt.settings.enabled=0;}
            else bt_open_role();
            // A failed first enable leaves the factory OFF preference intact.
            save=bt.mode || bt.saved.enabled;
            break;
        case BT_ROLE:
            bt.settings.role=bt.settings.role==BT_PERIPHERAL ? BT_CENTRAL : BT_PERIPHERAL;
            bt_open_role();
            save=1;
            break;
        case BT_SCAN:
            bt_radio_scan();
            bt.choosing=1;
            bt.menu=0;
            break;
        case BT_CONNECT:
            if (bt_radio_busy()) bt_radio_drop();
            else if (bt.settings.device.valid)
                bt_radio_connect(&bt.settings.device,bt.settings.reconnect);
            else llp_message="Scan devices first";
            break;
        case BT_AUTO:
            bt.settings.reconnect^=1;
            bt_radio_auto(bt.settings.reconnect);
            if (bt.settings.reconnect && !bt_radio_busy())
                bt_radio_connect(&bt.settings.device,1);
            save=1;
            break;
        case BT_FORGET:
            bt_radio_forget();
            memset(&bt.settings.device,0,sizeof bt.settings.device);
            save=1;
            break;
        }
    }
    if (save && bt_settings_save()) llp_message="Bluetooth save failed";
    if (bt.menu>=bt_menu_count()) bt.menu=0;
    panel_dirty=1;
}

static void bt_open_menu(void)
{
    bt.menu=bt.choosing=0;
    llp_message=0;
    page=BT_VIEW;
}
