// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>

enum { BT_OFF, BT_PERIPHERAL, BT_CENTRAL };
enum { BT_OK, BT_NO_TRIMS, BT_RF_ERROR };

int bt_radio_start(unsigned role, int (*read_flash)(uint32_t, void *, uint32_t));
void bt_radio_stop(void);
void bt_radio_drop(void);
void bt_radio_scan(void);
void bt_radio_end_scan(void);
typedef struct {
    uint8_t addr[6], random, valid;
    char name[17];
} BtDevice;
void bt_radio_connect(const BtDevice *device,unsigned reconnect);
void bt_radio_auto(unsigned reconnect);
void bt_radio_forget(void);
int bt_radio_choice(unsigned index,BtDevice *device);
int bt_radio_busy(void);
const char *bt_radio_local_name(void);
void bt_radio_poll(uint32_t now);
const char *bt_radio_status(void);
unsigned bt_radio_count(void);
const char *bt_radio_name(unsigned index, char address[13]);
int bt_radio_ready(void);
unsigned bt_radio_epoch(void);
uint32_t bt_radio_passkey(void);
int bt_radio_receive(uint32_t *packet, uint32_t *ms, uint32_t *frame);
int bt_radio_send(const uint8_t *bytes, unsigned n, uint32_t now);
uint32_t bt_receipt_ms(void);
uint32_t bt_receipt_frame(void);
