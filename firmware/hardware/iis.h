// SPDX-License-Identifier: GPL-3.0-only
int gpio_direction_output(uint32_t g, int v);
#include "iis_driver.h"

/* ===================== functions provided to the vendor I2S driver ===================== */
const uint8_t log_tag_const_d_AUDIO_IIS = 0, log_tag_const_e_AUDIO_IIS = 0, log_tag_const_i_AUDIO_IIS = 0;
const uint32_t config_asser = 0;
void log_print(int lvl, const char *tag, const char *fmt, ...) { (void)lvl; (void)tag; (void)fmt; }
int  printf(const char *fmt, ...) { (void)fmt; return 0; }
void *os_current_task_rom(void) { return 0; }
void cpu_assert_debug(void) { }
void P33_SYSTEM_RESET(void) { gpio_direction_output(9, 0); fm1_reboot(); }

void *malloc(unsigned n) { return dma_alloc(n); }
void free(void *p) { dma_free(p); }

static volatile uint32_t *jl_preg(uint32_t gpio, uint32_t off)
{
    uint32_t port = gpio >> 4;
    if (port == 3u || port > 7u) return 0;             /* no port D (flash) */
    if (port == 2u && (gpio & 15u) == 7u) return 0;    /* PC7 = display */
    return (volatile uint32_t *)(0x50000u + port * 0x40u + off);
}
static void jl_rmw(uint32_t g, uint32_t off, int on)
{
    volatile uint32_t *r = jl_preg(g, off);
    if (!r) return;
    if (on) *r |= 1u << (g & 15u); else *r &= ~(1u << (g & 15u));
}
int gpio_direction_input(uint32_t g)         { jl_rmw(g, 0x08, 1); return 0; }
int gpio_direction_output(uint32_t g, int v) { jl_rmw(g, 0x00, v); jl_rmw(g, 0x08, 0); return 0; }
int gpio_set_die(uint32_t g, int on)         { jl_rmw(g, 0x0C, on); return 0; }
int gpio_set_pull_up(uint32_t g, int on)     { jl_rmw(g, 0x10, on); return 0; }
int gpio_set_pull_down(uint32_t g, int on)   { jl_rmw(g, 0x14, on); return 0; }


static unsigned alnk_banks(void)
{
    unsigned con = *(volatile uint16_t *)0x12e00u;
    return ((con >> 13) & 1u) | (((con >> 12) & 1u) << 1);
}

static inline int dma_mismatch(uint32_t got, uint32_t expected, uint32_t values[2])
{
    if (got == expected) return 0;
    if (values) {
        values[0] = got;
        values[1] = expected;
    }
    return 1;
}

static inline const char *alnk_geometry_error(const AudioMode *mode, uint32_t values[2])
{
    if (dma_mismatch(heap_bytes, 4 * mode->half_bytes, values)) return "DMA arena size";
    if (dma_mismatch(*(volatile uint32_t *)0x12e10u, (uintptr_t)jl_heap, values)) return "TX DMA address";
    if (dma_mismatch(*(volatile uint32_t *)0x12e14u, (uintptr_t)(jl_heap + 2 * mode->words), values)) return "RX DMA address";
    if (dma_mismatch(*(volatile uint16_t *)0x12e20u, mode->words, values)) return "DMA ring length";
    return 0;
}

static void dma_sync(void) { __asm__ volatile("csync" ::: "memory"); }
