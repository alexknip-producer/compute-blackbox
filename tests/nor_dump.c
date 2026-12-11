// SPDX-License-Identifier: GPL-3.0-only
// Stream the production session handler against an immutable 1 MiB NOR model.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { FX_ORDER=5, FX_MODE=6, FX_OK=0, FX_IO=8, FX_COMMAND=0x48, FX_REPLY=0x49 };
static struct { unsigned resets, ota_req, uboot_req, config, suspended; } usb={.config=1};
static struct { int alt; } uac, uo;
static uint8_t ota_dec[16], model[1<<20];
static int flash_ok=1, active_mode=3, running=1;
static uint32_t usb_ms, nor_jedec=0x856014;
static unsigned reads, pauses, resumes;
static const char *scenario;

static unsigned fx_u16(const uint8_t *p) { return p[0] | (unsigned)p[1]<<8; }
static uint32_t fx_u32(const uint8_t *p) { return fx_u16(p) | (uint32_t)fx_u16(p+2)<<16; }
static void ota_wr32(uint8_t *p,uint32_t x) { for (unsigned i=0;i<4;i++) p[i]=x>>(8*i); }
static int transfer_active(void) { return 0; }
static void fm1_wdt_feed(void) {}
static int store_pause_audio(void) { assert(running); pauses++; running=0; return active_mode; }
static int store_resume_audio(int mode) { assert(!running && mode==active_mode); resumes++; running=1; return 1; }

static int ota_fread(unsigned addr,uint8_t *p,unsigned n)
{
    assert(!running && n==128 && addr<=sizeof model-n);
    reads++;
    memcpy(p,model+addr,n);
    if (!strcmp(scenario,"mismatch") && reads==8193) p[127]^=1;
    return 0;
}

static unsigned ota_take(void)
{
    if (fread(ota_dec+6,1,7,stdin)==7) return 14;
    if (!strcmp(scenario,"timeout")) usb_ms+=10000;
    else usb.config=0;
    return 0;
}

static int ota_send_msg(unsigned command,const uint8_t *p,unsigned n)
{
    assert(command==FX_REPLY && n<=136);
    fputc(n,stdout);
    assert(fwrite(p,1,n,stdout)==n);
    return fflush(stdout);
}

#include "../firmware/usb/nor_dump.h"

int main(int argc,char **argv)
{
    assert(argc==2);
    scenario=argv[1];
    for (unsigned i=0;i<sizeof model;i++)
        model[i]=(i*73u)^(i>>8)^(i>>16);
    ota_dec[2]=FX_COMMAND;
    assert(ota_take()==14);
    nor_request(ota_dec+6,7);
    assert(running && pauses==1 && resumes==1);
    if (!strcmp(scenario,"success")) assert(reads==16385); // lost acknowledgement
    return 0;
}
