// SPDX-License-Identifier: GPL-3.0-only
static void bt_view(void)
{
    static const char *const titles[]={"BLUETOOTH","PERIPHERAL","CENTRAL","SCAN DEVICES"};
    line(0,titles[bt.section],NAME,WHT,BLK);
    unsigned count=bt_menu_count();
    if (bt.menu>=count) bt.menu=0;
    bt.shown_device.valid=0;
    if (bt.section==BT_SCAN_MENU) {
        char addr[13];
        unsigned selected=bt.menu;
        line(1,bt.mode==BT_CENTRAL ? bt_status() : "Central OFF",MEDIUM,UI_DIM,BLK);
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
    const char *help=bt.failure ? bt_error_text() : *key ? key : "Push: select  2xHOME back";
    line(5,llp_message ? llp_message : help,SMALL,UI_DIM,BLK);
}
