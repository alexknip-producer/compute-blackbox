// SPDX-License-Identifier: GPL-3.0-only
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static uint32_t registers[10];
#define FM1_CLK_CON1_BT registers[0]
#define FM1_WL_BTEN registers[1]
#define FM1_BLE_IEN registers[2]
#define FM1_BLE_G2EN registers[3]
#define FM1_BLE_IACK registers[4]
#define FM1_BLE_CON registers[5]
#define FM1_BT_BLE_EN registers[6]
#define FM1_BT_BB_BASE registers[7]
#define FM1_BT_BB_END registers[8]
#define FM1_BT_PLL_TBL registers[9]
static uint32_t fm1_ble_pll_tbl[81 * 3];
static struct { unsigned bbp_timeouts, spi_timeouts, bad_op; } fm1_ble_rf_stat;

#include "../firmware/ble/radio.c"

static uint32_t receipt;
uint32_t bt_receipt_ms(void) { return receipt; }
uint32_t bt_receipt_frame(void) { return receipt*48u; }

static void expect_tx(uint32_t packet,unsigned time)
{
    uint32_t next,ms;
    assert(ble_app_midi_peek(&next,&ms));
    assert(next==packet && ms==time);
    ble_app_midi_pop();
}

int main(void)
{
    uint32_t packet,ms,frame;
    const uint8_t sysex[]={0xf0,0x7d,1,2,0xf7};
    const uint8_t note[]={0x90,60,100};
    assert(!bt_radio_send(note,sizeof note,100));
    link.role=BT_CENTRAL;
    link.ready=1;
    assert(bt_radio_send(sysex,sizeof sysex,100));
    assert(bt_radio_send(note,sizeof note,101));
    expect_tx(0x017df004,100);
    expect_tx(0x00f70206,100);
    expect_tx(0x643c9009,101);
    assert(!ble_app_midi_peek(&packet,&ms));

    for (unsigned i=0;i<BT_QUEUE-1;++i) assert(bt_radio_send(note,sizeof note,102));
    assert(!bt_radio_send(sysex,sizeof sysex,102)); // An entire message or nothing.
    assert(link.tx_write-link.tx_read==BT_QUEUE-1);

    receipt=300;
    ble_app_midi_in(0xf80f,8188,4);
    ble_app_midi_in(0xf80f,4,4);
    assert(bt_radio_receive(&packet,&ms,&frame) && packet==0xf80f && ms==292 && frame==14400);
    assert(bt_radio_receive(&packet,&ms,&frame) && ms==300);

    for (unsigned i=0;i<BT_QUEUE+1;++i) ble_app_midi_in(0x643c9009,4,4);
    unsigned epoch=bt_radio_epoch();
    assert(!bt_radio_receive(&packet,&ms,&frame));
    assert(bt_radio_epoch()==epoch+1);
    assert(!ble_app_midi_peek(&packet,&ms));

    // The controller can advertise its name without the MIDI UUID.
    uint8_t pdu[]={0x40,16,1,2,3,4,5,0xc0,9,9,'F','o','o','t','C','t','r','l'};
    bt_scan_report(pdu,sizeof pdu,0,500);
    link.count=ble_scan_list(&link.nearby,link.listed);
    char address[13];
    assert(bt_radio_count()==1 && ble_eq((const uint8_t *)bt_radio_name(0,address),
                                         (const uint8_t *)"FootCtrl",9));
    bt_radio_stop();
    assert(!bt_radio_ready() && !bt_radio_send(note,sizeof note,600));
    puts("PASS M9 BLE transport: TX backpressure, RX timestamps, overflow, legacy Chocolate and OFF");
}
