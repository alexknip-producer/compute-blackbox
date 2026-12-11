// SPDX-License-Identifier: GPL-3.0-only
// USB foreground only. While parked, service only requests for this snapshot.
// Polling TIMER5, watchdog and the USB MIDI endpoints continue independently.
enum { NOR_DUMP=61, NOR_OPEN=65535, NOR_CLOSE=65534, NOR_PAGE=128, NOR_PAGES=8192 };

static void nor_request(const uint8_t *first, unsigned length)
{
    uint8_t reply[8+NOR_PAGE];
    uint32_t owner=fx_u32(first+1), reset=usb.resets, touched=usb_ms;
    unsigned next=0;
    int parked=-1;
    const uint8_t *p=first;
    for (;;) {
        if (p) {
            unsigned page=fx_u16(p+5), count=8;
            memcpy(reply,p,7);
            reply[7]=FX_ORDER;
            if (length==7 && owner && fx_u32(p+1)==owner) {
                if (page==NOR_CLOSE) {
                    reply[7]=parked<0 || store_resume_audio(parked) ? FX_OK : FX_MODE;
                    ota_send_msg(FX_REPLY,reply,count);
                    return;
                }
                if (page==NOR_OPEN) {
                    if (parked<0 && flash_ok && active_mode>=0 && !transfer_active() &&
                        !uac.alt && !uo.alt && !usb.ota_req && !usb.uboot_req)
                        parked=store_pause_audio();
                    if (parked>=0) {
                        ota_wr32(reply+8,nor_jedec);
                        ota_wr32(reply+12,NOR_PAGE*NOR_PAGES);
                        count=16;
                        reply[7]=FX_OK;
                    } else reply[7]=FX_MODE;
                } else if (parked>=0 && page<2*NOR_PAGES &&
                           (page==next || page+1==next)) {
                    reply[7]=ota_fread((page%NOR_PAGES)*NOR_PAGE,reply+8,NOR_PAGE) ? FX_IO : FX_OK;
                    if (!reply[7]) {
                        count+=NOR_PAGE;
                        next=page+1;
                    }
                }
            }
            if (!reply[7]) touched=usb_ms;
            if (ota_send_msg(FX_REPLY,reply,count) || parked<0) break;
        }
        fm1_wdt_feed();
        usb.ota_req=usb.uboot_req=0;
        if (!usb.config || usb.suspended || usb.resets!=reset || usb_ms-touched>=10000u) break;
        unsigned decoded=ota_take();
        p=decoded>=14 && ota_dec[2]==FX_COMMAND && ota_dec[6]==NOR_DUMP ? ota_dec+6 : NULL;
        if (p) length=decoded-7;
    }
    if (parked>=0) store_resume_audio(parked);
}
