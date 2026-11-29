// SPDX-License-Identifier: GPL-3.0-only
#include "iis.h"

static DmaPair dma;
static Master master;
static void callback(Direction dir, uint8_t *data, int len)
{
    uint16_t banks = *(volatile uint16_t *)0x12e00u;
    uintptr_t tx = *(volatile uint32_t *)0x12e10u;
    uintptr_t rx = *(volatile uint32_t *)0x12e14u;
    dma_callback(&dma, &master, dir, (int32_t *)data, len, fm1_ticks(),
                 (int32_t *)(rx + ((banks >> 13) & 1u) * HALF_BYTES),
                 (int32_t *)(tx + ((banks >> 12) & 1u) * HALF_BYTES));
}

static void receive(void *priv, uint8_t *data, int len, uint8_t channel)
{
    (void)priv;
    if (channel == 1) callback(RX, data, len);
}

static void transmit(void *priv, uint8_t *data, int len, uint8_t channel)
{
    (void)priv;
    if (channel == 0) callback(TX, data, len);
}

extern void isr_alnk0(void);
static volatile uint32_t max_irq_ticks;
void fm1_alnk0_irq(void)
{
    uint32_t begin = fm1_ticks();
    iis_irq_handler(0);
    uint32_t elapsed = fm1_ticks() - begin;
    if (elapsed > max_irq_ticks) max_irq_ticks = elapsed;
    if (elapsed >= HALF_TICKS) ++dma.faults;
}

static int configure_audio(void)
{
    static struct iis_platform_data pins = {
        .channel_in = 2, .channel_out = 1, .port_sel = IIS_PORTA,
        .data_width = 3, .mclk_output = 1, .sr_points = 2 * AUDIO_FRAMES,
    };
    iis_set_enc_data_handler(0, receive, 0);
    iis_set_dec_data_handler(0, transmit, 0);
    if (iis_open(&pins, 0) || iis_set_sample_rate(AUDIO_RATE, 0)) return 0;
    iis_channel_on(3, 0);
    fm1_irq_attach(FM1_IRQ_ALNK0, isr_alnk0, 3);
    return 1;
}

static void mute_hardware(void)
{
    gpio_direction_output(9, 0);
    fm1_irq_mask(FM1_IRQ_ALNK0);
}
