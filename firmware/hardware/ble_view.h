// SPDX-License-Identifier: GPL-3.0-only
static void bt_view(void)
{
    static const char *const titles[]={"BLUETOOTH","DEVICE SETTINGS","HOST SETTINGS","SCAN DEVICES"};
    line(0,titles[bt.section],NAME,WHT,BLK);
    unsigned count=bt_menu_count();
    if (bt.menu>=count) bt.menu=count-1;
    bt.shown_device.valid=0;
    if (bt.section==BT_SCAN_MENU) {
        char addr[13];
        unsigned selected=bt.menu;
        line(1,bt.mode!=BT_CENTRAL ? "Host OFF" :
            count==BT_SCAN_FIRST_DEVICE ? "No devices yet" : bt_status(),MEDIUM,UI_DIM,BLK);
        if (selected>=BT_SCAN_FIRST_DEVICE) bt_radio_choice(selected-BT_SCAN_FIRST_DEVICE,&bt.shown_device);
        for (unsigned row=0;row<3;++row) {
            int index=(int)selected+(int)row-1;
            const char *name=index<0 || (unsigned)index>=count ? "" :
                             index==BT_RESCAN_ROW ? "Scan again" : index==BT_SCAN_BACK_ROW ? "Back" :
                             bt_radio_name(index-BT_SCAN_FIRST_DEVICE,addr);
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
    const char *help=bt.failure ? bt_error_text() :
        bt.section==BT_SCAN_MENU && bt.mode==BT_CENTRAL && count==BT_SCAN_FIRST_DEVICE ? "Scanning...  2xHOME back" :
        *key ? key : "Push: select  2xHOME back";
    line(5,llp_message ? llp_message : help,SMALL,UI_DIM,BLK);
}
