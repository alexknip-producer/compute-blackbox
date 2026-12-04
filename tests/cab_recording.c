#include <stdint.h>
#include <string.h>
#include <assert.h>
#include "llfx.h"
extern void llfx_process(void *,const uint8_t *,int32_t *,unsigned);
int main(void)
{
    uint8_t state_a[672]={0},state_b[672]={0},p[LLFX_RAW_INPUT_PORT_BYTES]={0};
    int32_t raw[32],a[32],b[32];
    p[1]=50;p[2]=50;p[3]=50;p[4]=80;
    const int32_t *source=raw;
    memcpy(p+LLFX_RAW_INPUT_OFFSET,&source,sizeof source);
    for (unsigned model=0;model<7;++model) {
        memset(state_a,0,sizeof state_a);memset(state_b,0,sizeof state_b);p[0]=model;
        for (unsigned frame=0;frame<32;++frame) {
            raw[frame]=(int32_t)(0xa5000000u | ((frame*1777-17000)&0xffffff));
            a[frame]=b[frame]=((int)frame-8)*10000;
        }
        p[5]=0;llfx_process(state_a,p,a,16);
        p[5]=2;llfx_process(state_b,p,b,16);
        for (unsigned i=0;i<16;++i) {
            assert(b[2*i]==llfx_raw_input_sample(raw,i,0));
            assert(a[2*i+1]==b[2*i+1]);
        }
    }
    return 0;
}
