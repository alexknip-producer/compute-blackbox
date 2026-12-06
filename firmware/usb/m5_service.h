// SPDX-License-Identifier: GPL-3.0-only
#if COMPUTE_M6
#include "m6_service.h"
#endif
#if COMPUTE_BLE
// Foreground owns both transports and the existing shared Flash staging buffer.
// Keep an interrupted USB transfer exclusive until its inactivity deadline.
static uint32_t usb_transfer_at __attribute__((section(".ble.core")));
_Static_assert(BT_EDITOR_REPLY >= STORE_REPLY_BYTES && BT_EDITOR_REQUEST >= 13+sizeof(MicroRecord),
               "BLE editor envelope");
static void wireless_editor_service(void)
{
    uint8_t p[BT_EDITOR_REQUEST],reply[BT_EDITOR_REPLY];
    uint32_t generation;
    int authorized;
    unsigned n=bt_editor_take(p,&generation,&authorized);
    if (!n) return;
    unsigned size=1;
    reply[0]=FX_FORMAT;
    if (n==1 && !p[0]) {
        unsigned len=0;
        while (len<sizeof(product)-12 && FELUCCA_ID_PTR[len]) ++len;
        reply[0]=0;
        reply[1]=bt_editor_value_size();
        memcpy(reply+2,FELUCCA_ID_PTR,len);
        size=2+len;
    } else if (n==1 && p[0]==1) {
        // Also works when the central cached the original write/notify declaration.
        bt_editor_status(reply);
        size=6;
    } else if (n>=7) {
        memcpy(reply,p,7);
        size=8;
        unsigned op=p[0];
        int edit=op==ED_EDIT || op==CP_ACTION || (op==ED_MICRO && n>=13 && p[11]>=MP_LOAD);
        int allowed=op==FX_LIST || op==IR_LIST || op==FX_SLOT_COUNT ||
                    (op>=ED_STATE && op<=CP_ACTION) || op==ED_MICRO || op==ED_EVENTS;
        int uses_transfer=edit || op==ED_MICRO;
        if (!allowed) reply[7]=19; // requires USB
        else if ((edit || op==ED_EVENTS) && !authorized) reply[7]=18; // authorize on pedal
        else if (uses_transfer && fx_upload.id && (!fx_upload.committed || fx_upload.committed==STORAGE_READ) &&
                 usb.config && usb_ms-usb_transfer_at<20000) reply[7]=20;
        else if (op==ED_EVENTS) {
            unsigned bytes=editor_events_request(&ble_events,p,n,reply,usb_ms,generation);
            if (bytes) size=bytes;
            else reply[7]=FX_FORMAT;
        } else {
            if (uses_transfer && fx_upload.id && (!fx_upload.committed || fx_upload.committed==STORAGE_READ))
                fx_upload.id=0;
            unsigned bytes=store_dispatch(p,n,reply);
            if (bytes) size=bytes;
            else reply[7]=FX_FORMAT;
        }
    }
    unsigned skip=n>=7 && p[0]==ED_EDIT && (p[6]&0x80) ? 7 : 0;
    bt_editor_finish(generation,reply+skip,size-skip);
}
#endif
static void fx_service(void)
{
    unsigned decoded = ota_service();
    if (decoded >= 14 && ota_dec[2] == FX_COMMAND) {
#if COMPUTE_M6
#if COMPUTE_BLE
        if (ota_dec[6]==FX_BEGIN || (fx_upload.id && fx_u32(ota_dec+7)==fx_upload.id) ||
            ota_dec[6]==STORAGE_READ) usb_transfer_at=usb_ms;
#endif
        if (store_service(ota_dec+6, decoded)) return;
#endif
        uint8_t reply[8];
        memcpy(reply, ota_dec+6, 7);
        reply[7] = fx_request(ota_dec+6, decoded-7);
        ota_send_msg(FX_REPLY, reply, sizeof reply);
    }
}
