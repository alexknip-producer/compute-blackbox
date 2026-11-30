// SPDX-License-Identifier: GPL-3.0-only
#if COMPUTE_M6
#include "m6_service.h"
#endif
static void fx_service(void)
{
    unsigned decoded = ota_service();
    if (decoded >= 14 && ota_dec[2] == FX_COMMAND) {
#if COMPUTE_M6
        if (store_service(ota_dec+6, decoded)) return;
#endif
        uint8_t reply[8];
        memcpy(reply, ota_dec+6, 7);
        reply[7] = fx_request(ota_dec+6, decoded-7);
        ota_send_msg(FX_REPLY, reply, sizeof reply);
    }
}
