// SPDX-License-Identifier: GPL-3.0-only
static void bt_view(void)
{
    if (!bt.mode) {
        // OFF rendering reads only presentation state, including after a reset
        // or a failed role change. Never inspect a NOLOAD radio object here.
        line(0,"BLUETOOTH",NAME,WHT,BLK);
        line(1,"OFF",MEDIUM,YEL,BLK);
        line(2,"",MEDIUM,WHT,BLK);
        line(3,"Bluetooth",MEDIUM,BLK,YEL);
        char detail[40]="Stage ";
        if (bt.failure) {
            BtDiagnostic d;
            bt_radio_diagnostic(&d);
            char *end=number(detail+6,d.step);
            memcpy(end,"  RF group ",11);
            number(end+11,d.group);
        }
        line(4,bt.failure ? detail : "",SMALL,UI_DIM,BLK);
        line(5,bt.failure ? bt_status() : llp_message ? llp_message : "Push: enable  2xHOME back",SMALL,UI_DIM,BLK);
        return;
    }
    line(0,bt.choosing?"SCAN DEVICES":"BLUETOOTH",NAME,WHT,BLK);
    unsigned count=bt_menu_count();
    if (bt.menu>=count) bt.menu=0;
    bt.shown_device.valid=0;
    if (bt.choosing) {
        char addr[13];
        unsigned selected=bt.menu;
        line(1,bt_status(),MEDIUM,UI_DIM,BLK);
        if (selected) bt_radio_choice(selected-1,&bt.shown_device);
        for (unsigned row=0;row<3;++row) {
            int index=(int)selected+(int)row-1;
            const char *name=index<0 || (unsigned)index>=count ? "" :
                             index==0 ? "Back" : bt_radio_name(index-1,addr);
            line(row+2,name,MEDIUM,row==1?BLK:WHT,row==1?YEL:BLK);
        }
    } else {
        unsigned item=bt_menu_item(bt.menu);
        line(1,bt_menu_value(item),MEDIUM,YEL,BLK);
        for (unsigned row=0;row<3;++row) {
            int index=(int)bt.menu+(int)row-1;
            const char *label=index<0 || (unsigned)index>=count ? "" :
                              bt_menu_label(bt_menu_item(index));
            line(row+2,label,MEDIUM,row==1?BLK:WHT,row==1?YEL:BLK);
        }
    }
    char passkey[13];
    const char *key=bt_passkey(passkey);
    const char *help=bt.failure ? bt_status() : *key ? key : "Push: select  2xHOME back";
    line(5,llp_message ? llp_message : help,SMALL,UI_DIM,BLK);
}
