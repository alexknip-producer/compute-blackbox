// SPDX-License-Identifier: GPL-3.0-only
static void bt_scan_view(void)
{
    unsigned count=bt.mode==BT_CENTRAL ? bt_radio_count() : 0;
    cell(0,0,153,"SCAN DEVICES",NAME,WHT,BLK,FLAT);
    cell(0,1,87,"Hold: rescan",SMALL,UI_DIM,BLK,FLAT);
    char summary[32], *end=number(summary,count);
    memcpy(end," found",7);
    cell(1,0,128,summary,MEDIUM,YEL,BLK,FLAT);
    cell(1,1,112,bt_status(),MEDIUM,UI_DIM,BLK,FLAT);
    bt_scan_pick(bt_scan_focus(count));
    unsigned first=bt.menu ? bt.menu-1 : 0;
    if (count<=4) first=0;
    else if (first+4>count) first=count-4;
    for (unsigned row=0;row<4;++row) {
        unsigned i=first+row;
        char addr[13];
        int selected=i<count && i==bt.menu;
        line(row+2,i<count ? bt_radio_name(i,addr) : "",MEDIUM,selected?BLK:WHT,selected?YEL:BLK);
    }
}

static void bt_view(void)
{
    if (bt.section==BT_SCAN_MENU) {bt_scan_view(); return;}
    static const char *const titles[]={"BLUETOOTH","DEVICE SETTINGS","HOST SETTINGS"};
    line(0,titles[bt.section],NAME,WHT,BLK);
    uint8_t rows[BT_MENU_MAX];
    unsigned count=bt_menu_items(rows);
    bt.menu=bt_menu_focus(rows,count);
    bt.cursor[bt.section]=rows[bt.menu];
    if (bt.section==BT_HOST_MENU) {
        const BtDevice *device=bt.target.valid ? &bt.target : &bt.settings.device;
        cell(1,0,124,device->valid ? device->name : "--",MEDIUM,YEL,BLK,FLAT);
        cell(1,1,116,bt_status(),MEDIUM,UI_DIM,BLK,FLAT);
    } else line(1,"",SMALL,WHT,BLK);
    unsigned first=bt.menu ? bt.menu-1 : 0;
    if (count<=3) first=0;
    else if (first+3>count) first=count-3;
    for (unsigned row=0;row<3;++row) {
        unsigned i=first+row;
        if (i>=count) {line(row+2,"",MEDIUM,WHT,BLK); continue;}
        unsigned item=rows[i], fg=i==bt.menu ? BLK : WHT, bg=i==bt.menu ? YEL : BLK;
        const char *value=bt_menu_value(item);
        if (*value) {
            cell(row+2,0,115,bt_menu_label(item),MEDIUM,fg,bg,FLAT);
            cell(row+2,1,125,value,MEDIUM,fg,bg,FLAT);
        } else line(row+2,bt_menu_label(item),MEDIUM,fg,bg);
    }
    char passkey[13];
    const char *key=bt_passkey(passkey);
    const char *failure=bt.failure ? bt_error_text() : bt_radio_failure();
    const char *help=*failure ? failure : *key ? key : "Push: select  2xHOME back";
    line(5,llp_message ? llp_message : help,SMALL,UI_DIM,BLK);
}
