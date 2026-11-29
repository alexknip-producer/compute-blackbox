// SPDX-License-Identifier: GPL-3.0-only
#pragma once
struct iis_platform_data {
    uint8_t channel_in, channel_out, port_sel, data_width, mclk_output, slave_mode,
            update_edge, f32e, keep_alive, sel, width_16_to_24;
    uint16_t dump_points_num, sr_points;
};
int  iis_open(struct iis_platform_data *pd, uint8_t index);
int  iis_set_sample_rate(int sample_rate, uint8_t index);
void iis_close(uint8_t index);
void iis_channel_off(uint8_t channel, uint8_t index);
void iis_channel_on(uint8_t channel, uint8_t index);
void iis_set_enc_data_handler(void *priv, void (*cb)(void *, uint8_t *, int, uint8_t), uint8_t index);
void iis_set_dec_data_handler(void *priv, void (*cb)(void *, uint8_t *, int, uint8_t), uint8_t index);
void iis_irq_handler(uint8_t index);
#define IIS_PORTA 0

// iis_open makes a single initialization-time allocation for both DMA rings.
static int32_t jl_heap[4 * SLOTS * MAX_FRAMES] __attribute__((aligned(8)));
static unsigned heap_bytes, requested_bytes;
static void *dma_alloc(unsigned n)
{
    if (!n || n != requested_bytes || n > sizeof jl_heap || heap_bytes) return 0;
    heap_bytes = n;
    memset(jl_heap, 0, n);
    return jl_heap;
}
static void dma_free(void *p)
{
    if (p == jl_heap) heap_bytes = 0;
}
