// SPDX-License-Identifier: GPL-3.0-only
#include <stdint.h>
#include "raw.h"
#include "fm1_time.h"
#include "fm1_sys.h"
#include "fm1_irq.h"
#include "fm1_guard.h"
#include "fm1_adc.h"
#include "libc.c"
#include "display.h"
#include "audio.h"

static volatile struct { uint32_t magic, pending, failed; } guard __attribute__((section(".noinit")));
#include "update.h"

static void fm1_fault(const fm1_crash_t *crash)
{
    (void)crash; // Vector, PC and registers remain in the BSP .noinit crash record.
    mute_hardware();
    fm1_reboot();
}

static char *number(char *out, unsigned value)
{
    if (value >= 10) out = number(out, value / 10);
    *out++ = '0' + value % 10;
    *out = 0;
    return out;
}

static void render_master(unsigned position)
{
    char line[20];
    char *end = number(line, position);
    *end++ = '%';
    *end = 0;
    lcd_rect(8, 64, 146, 52, BLK);
    lcd_text(8, 64, line, WHT, BLK, 3);
    if (!position) {
        lcd_text(8, 104, "MUTE", WHT, BLK, 1);
        return;
    }
    int db = master_db_tenths(position);
    line[0] = db < 0 ? '-' : '+';
    unsigned magnitude = db < 0 ? -db : db;
    end = number(line + 1, magnitude / 10);
    *end++ = '.';
    end = number(end, magnitude % 10);
    *end++ = ' ';
    *end++ = 'd';
    *end++ = 'B';
    *end = 0;
    lcd_text(8, 104, line, WHT, BLK, 1);
}

// Use a small ADC deadband around the previous bin to avoid chatter while
// retaining every integer setting, including unity. PA10 is ADC channel 2.
static unsigned knob_position(int sample, unsigned previous)
{
    int value = (sample - 12) * 100;
    if (value <= 0) return 0;
    if (value >= 99800) return 100;
    int distance = value - (int)previous * 998;
    if (distance >= -650 && distance <= 650) return previous;
    return (value + 499) / 998;
}

static void run(void)
{
    gpio_direction_output(9, 0);
    lcd_init();
    lcd_rect(0, 0, 240, 240, BLK);
    lcd_text(8, 12, "COMPUTE 0.1.0", WHT, BLK, 2);
    lcd_text(8, 44, "MASTER", WHT, BLK, 1);
    lcd_text(8, 180, "44.1 kHz   DMA64   24-bit", WHT, BLK, 1);
    lcd_text(8, 208, "HOLD HOME 2s: USB RECOVERY", WHT, BLK, 1);
    unsigned home = 1u << 1;
    FM1_PR(FM1_PA, FM1_DIR) |= home | (1u << 10);
    FM1_PR(FM1_PA, FM1_DIE) |= home;
    FM1_PR(FM1_PA, FM1_PU) |= home;
    FM1_PR(FM1_PA, FM1_DIE) &= ~(1u << 10);
    FM1_PR(FM1_PA, FM1_PU) &= ~(1u << 10);
    FM1_PR(FM1_PA, FM1_PD) &= ~(1u << 10);

    update_init();
    int configured = configure_audio();
    fm1_irq_enable_all();
    unsigned position = 0, shown = 101, shown_clip = 2, last_status = 4;
    uint32_t previous_sample = 0, home_since = 0, last_block = 0, last_progress = 0;
    int filtered = -1, audible = 0, seen_audio = 0;
    uint32_t displayed_faults = UINT32_MAX;
    for (;;) {
        fm1_wdt_feed();
        update_service();
        uint32_t now = usb_ms;
        if (FM1_PR(FM1_PA, FM1_IN) & home) home_since = now;
        else if (now - home_since >= 2000) recovery();
        if (now - previous_sample < 10) continue;
        previous_sample = now;
        (void)fm1_adc_read(2);
        int sample = fm1_adc_read(2);
        if (sample >= 0) {
            filtered = filtered < 0 ? sample * 8 : filtered + sample - filtered / 8;
            position = knob_position(filtered / 8, position);
        }

        // Foreground and ALNK run on the same core. No old block can publish
        // a clip between the new target and the clear or after this transaction.
        fm1_irq_off();
        uint32_t blocks = dma.transfers;
        uint32_t faults = dma.faults;
        if (audible || !configured) master_set(&master, position);
        unsigned clipped = master.clipped;
        fm1_irq_on();
        if (blocks != last_block) {
            seen_audio = 1;
            last_progress = now;
            last_block = blocks;
        }
        int healthy = configured && seen_audio && now - last_progress < 40;
        if (audible && !healthy) {
            mute_hardware();
            configured = audible = 0;
        }
        if (!audible && healthy && now >= 30 && filtered >= 0) {
            gpio_direction_output(9, 1); // TX has played silence. Next target ramps up.
            audible = 1;
        }
        unsigned status = !healthy ? 0 : faults ? 1 : 2;
        if (status != last_status) {
            lcd_rect(8, 152, 224, 12, BLK);
            lcd_text(8, 152, !status ? "AUDIO STOPPED" : status == 1 ? "DMA ORDER FAULT" : "RAW THRU", status == 2 ? GRN : YEL, BLK, 1);
            last_status = status;
        }
        if (faults != displayed_faults) {
            char line[20] = "FAULTS ";
            number(line + 7, faults);
            lcd_rect(8, 166, 180, 10, BLK);
            lcd_text(8, 166, line, WHT, BLK, 1);
            displayed_faults = faults;
        }
        if (position != shown) {
            render_master(position);
            shown = position;
        }
        if (clipped != shown_clip) {
            lcd_rect(164, 46, 68, 20, clipped ? RED : BLK);
            if (clipped) lcd_text(166, 48, "CLIP", WHT, RED, 2);
            shown_clip = clipped;
        }
        if (guard.pending && now >= 6000 && healthy) guard.failed = guard.pending = 0;
    }
}

void fm1_cstart(void)
{
    extern uint32_t _rt_load[], _data_start[], _data_end[], _data_load[], _bss_start[], _bss_end[];
    uint32_t *dest, *src;
    fm1_time_init();
    fm1_p33_write(0x94u, 0); // Disable stock long-press reset.
    fm1_wdt_arm(0x0d);
    if (guard.magic != 0x43505531 || guard.pending > 1 || guard.failed > 1) {
        guard.magic = 0x43505531;
        guard.failed = guard.pending = 0;
    }
    if (guard.pending && ++guard.failed >= 2) {
        guard.failed = guard.pending = 0;
        gpio_direction_output(9, 0);
        fm1_enter_uboot();
    }
    guard.pending = 1;
    fm1_irq_init();
    for (dest = _bss_start; dest < _bss_end;) *dest++ = 0;
    for (dest = _data_start, src = _data_load; dest < _data_end;) *dest++ = *src++;
    for (dest = _rt_start, src = _rt_load; dest < _rt_end;) *dest++ = *src++;
    fm1_guard_enable(FM1_GUARD_STACK | FM1_GUARD_WRITE | FM1_GUARD_BUS | FM1_GUARD_PC);
    run();
}
