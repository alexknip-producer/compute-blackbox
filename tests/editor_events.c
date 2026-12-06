/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdint.h>
#include <string.h>

#define COMPUTE_BLE 1
#define SXQ 64
enum { FX_OK };
static struct { int config; } usb;
static unsigned so_w,so_r;
static uint32_t revision;
static unsigned samples,usb_sent,ble_sent,ble_room;
static uint8_t last_usb[11],last_ble[11];
static uint32_t editor_revision(void) { ++samples; return revision; }
static unsigned fx_u16(const uint8_t *p) { return p[0]|(unsigned)p[1]<<8; }
static uint32_t fx_u32(const uint8_t *p) { return fx_u16(p)|(uint32_t)fx_u16(p+2)<<16; }
static void ota_wr32(uint8_t *p,uint32_t v)
{
    for (unsigned i=0;i<4;++i) p[i]=v>>(8*i);
}
static int ota_send_msg(uint32_t type,const uint8_t *p,unsigned n)
{
    assert(type==0x4a && n==sizeof last_usb);
    memcpy(last_usb,p,n);
    ++usb_sent;
    return 0;
}
static int bt_editor_event(uint32_t generation,const uint8_t *p,unsigned n)
{
    assert(generation==3 && n==sizeof last_ble);
    if (!ble_room) return 0;
    memcpy(last_ble,p,n);
    ++ble_sent;
    return 1;
}
#include "../firmware/usb/editor_events.h"

int main(void)
{
    uint8_t reply[20], sub[]={ED_EVENTS,1,0,0,0,0,0,1,12,0,0,0};
    usb.config=1;
    editor_events_service(0,1,32);
    assert(samples==0);
    assert(editor_events_request(&usb_events,sub,sizeof sub,reply,32,0)==8);
    assert(editor_events_request(&ble_events,sub,sizeof sub,reply,32,3)==8);
    editor_events_service(0,1,32);
    assert(usb_sent==1 && ble_sent==0 && ble_events.throttled==1);
    assert(fx_u32(last_usb+1)==12 && fx_u16(last_usb+5)==1);
    revision=1;
    so_w=SXQ;
    editor_events_service(0,1,64);
    assert(usb_sent==1 && usb_events.throttled==1);
    revision=2;
    so_r=SXQ;
    ble_room=1;
    editor_events_service(1,1,96);
    assert(usb_sent==1 && ble_sent==0);
    editor_events_service(0,1,96);
    assert(usb_sent==2 && ble_sent==1 && usb_events.coalesced==1 && ble_events.coalesced==2);
    assert(fx_u16(last_usb+5)==2 && fx_u32(last_usb+7)==2 && fx_u32(last_ble+7)==2);
    sub[5]=1;
    assert(editor_events_request(&usb_events,sub,7,reply,97,0)==20);
    assert(fx_u32(reply+8)==2 && fx_u32(reply+12)==1 && fx_u32(reply+16)==1);
    sub[5]=0;
    assert(editor_events_request(&usb_events,sub,sizeof sub,reply,2000,0)==8);
    editor_events_service(0,1,6032);
    assert(usb_sent==2 && ble_events.token==0 && usb_events.token==12);
    usb.config=0;
    editor_events_service(0,1,6033);
    assert(usb_events.token==0);
    return 0;
}
