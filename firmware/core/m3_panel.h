// SPDX-License-Identifier: GPL-3.0-only
// Black Box controls and chromatic meter adapted from the pinned OpenPocket
// openpocket.c and ui.h (see NOTICE.md). All UI operations run in foreground.
enum { KEY_FX = 1, KEY_HOME = 2, FOOT_UP = 4, FOOT_DOWN = 8, KEY_PUSH = 16,
       FEET = FOOT_UP | FOOT_DOWN, ROM_KEYS = KEY_HOME | KEY_FX };
enum { PLAY, SETTINGS, EDIT_VALUE, TUNER, FX_VIEW, FX_EDIT, CPU_VIEW };
enum { GATE_SERVICE, TUNER_SERVICE, USB_SERVICE,
#if COMPUTE_M5
       CPU_SERVICE,
#if COMPUTE_ADAPTIVE
       LATENCY_SERVICE,
#endif
       FX_SERVICE, SERVICE_COUNT = FX_SERVICE + FX_SLOTS
#else
       SERVICE_COUNT
#endif
};
enum { GATE_ON, THRESHOLD, ATTACK, RELEASE, USB_SEND, OUTPUT, LATENCY_MODE, DSP_LIMIT };
static const char *const services[] = {"Smart Gate", "Tuner", "USB Audio"};
static const char *const fields[] = {"Gate", "Threshold", "Attack", "Release", "USB send", "Output", "Mode", "DSP LIMIT"};
static unsigned page, service, field, panel_dirty = 1;
static unsigned idle_pa, idle_ph, enc_last;
static int enc_partial;
static volatile uint32_t enc_position;
static uint32_t enc_seen;
static int shown_note = -2, shown_cents;

// Sample on the 1 ms TIMER5 tick even while the foreground paints the LCD.
// The reference subtracts the quadrature table and uses four edges per detent.
static void panel_encoder_tick(void)
{
    static const int8_t qdec[16] = {0,-1,1,0, 1,0,0,-1, -1,0,0,1, 0,1,-1,0};
    unsigned next = FM1_PR(FM1_PC, FM1_IN) & 3;
    if (next == enc_last) return;
    if ((next ^ enc_last) == 3) enc_partial = 0; // phase skipped
    else enc_partial -= qdec[(enc_last << 2) | next];
    enc_last = next;
    if (enc_partial == 4) { ++enc_position; enc_partial = 0; }
    if (enc_partial == -4) { --enc_position; enc_partial = 0; }
}

static void panel_init(void)
{
    const unsigned push = (1u << 4) | (1u << 6);
    FM1_PR(FM1_PA, FM1_DIR) |= 15;
    FM1_PR(FM1_PA, FM1_DIE) |= 15;
    FM1_PR(FM1_PA, FM1_PU) |= 15;
    FM1_PR(FM1_PC, FM1_DIR) |= 3;
    FM1_PR(FM1_PC, FM1_DIE) |= 3;
    FM1_PR(FM1_PC, FM1_PU) |= 3;
    FM1_PR(FM1_PH, FM1_DIR) |= push;
    FM1_PR(FM1_PH, FM1_DIE) |= push;
    FM1_PR(FM1_PH, FM1_PU) |= push;
    fm1_delay_ms(30);
    idle_pa = FM1_PR(FM1_PA, FM1_IN) & 15;
    idle_ph = FM1_PR(FM1_PH, FM1_IN) & push;
    enc_last = FM1_PR(FM1_PC, FM1_IN) & 3;
}

static void panel_home(void)
{
    fm1_irq_off();
    tuning = 0;
    fm1_irq_on();
    page = PLAY;
    panel_dirty = 1;
}

static void panel_open_tuner(void)
{
    fm1_irq_off();
    tuning = 0;
    if (m3_admit(m3_load() | LOAD_TUNER)) {
        tuner.count = tuner.lag = tuner.multiple = 0;
        tuner.sum = tuner.previous = tuner.before = 0.f;
        tuner.note = -1;
        tuner.cents = 0;
        tuning = 1;
    }
    fm1_irq_on();
    page = TUNER; // the view also identifies an incompatible mode or load
    panel_dirty = 1;
}

static void panel_gate_toggle(void)
{
    fm1_irq_off();
    if (gate.enabled || m3_admit(m3_load() | LOAD_GATE)) {
        gate.enabled ^= 1;
        gate.gain = 1.f;
    }
    fm1_irq_on();
    panel_dirty = 1;
}

static unsigned wrapped(unsigned index, int step, unsigned count)
{
    return (index + count + step) % count;
}

#if COMPUTE_M5
static unsigned fx_selected, fx_field;
static int cpu0_percent = -1;

static void panel_effect_open(unsigned slot)
{
    fx_selected = slot;
    service = FX_SERVICE + slot;
    fx_field = 0;
    if (page != TUNER) page = FX_VIEW;
    panel_dirty = 1;
}

#if COMPUTE_ADAPTIVE
static const char *const latency_labels[] = {"MINIMAL", "FIXED 8", "FIXED 16", "FIXED 32", "FIXED 64", "FIXED 128"};
static unsigned latency_edit, limit_edit;
static unsigned latency_index(void)
{
    for (unsigned i = 0; i < sizeof latency_modes / sizeof latency_modes[0]; ++i)
        if (latency_modes[i] == fixed_mode) return i;
    return 0;
}
#endif

static const char *panel_service_name(void)
{
#if COMPUTE_ADAPTIVE
    if (service == LATENCY_SERVICE) return "LATENCY";
#endif
    if (service == CPU_SERVICE) return "CPU usage";
    if (service >= FX_SERVICE) return service == FX_SERVICE ? "Effect 1" : "Effect 2";
    return services[service];
}

static void panel_effect_turn(int step)
{
    FxInstance *inst = fx_live.slot[fx_selected];
    unsigned count = inst->image[32];
    if (!count) return;
    if (page == FX_VIEW) fx_field = wrapped(fx_field, step, count);
    else {
        const uint8_t *param = fx_param(inst->image, fx_field);
        int value = inst->value[fx_field] + step * param[15];
        if (value >= param[12] && value <= param[13]) {
            fm1_irq_off();
            inst->value[fx_field] = value;
            fm1_irq_on();
        }
    }
}
#else
#define panel_service_name() services[service]
#endif

static void panel_turn(int step)
{
    if (page == TUNER) return;
#if COMPUTE_M5
    if (page == CPU_VIEW) return;
    if (page == FX_VIEW || page == FX_EDIT) panel_effect_turn(step);
    else if (page == PLAY) {
        do service = wrapped(service, step, SERVICE_COUNT);
        while (service >= FX_SERVICE && !fx_live.slot[service-FX_SERVICE]);
        if (service >= FX_SERVICE) fx_selected = service - FX_SERVICE;
    }
#else
    if (page == PLAY) service = wrapped(service, step, SERVICE_COUNT);
#endif
#if COMPUTE_ADAPTIVE
    else if (service == LATENCY_SERVICE) {
        if (page == SETTINGS) {
            field = fixed_mode >= 0 && field == LATENCY_MODE ? DSP_LIMIT : LATENCY_MODE;
        } else if (field == LATENCY_MODE) {
            latency_edit = wrapped(latency_edit, step, sizeof latency_modes / sizeof latency_modes[0]);
        } else if ((step > 0 && limit_edit < 90) || (step < 0 && limit_edit > 50)) {
            limit_edit += step;
        }
    }
#endif
    else if (page == SETTINGS) {
        unsigned first = service == GATE_SERVICE ? GATE_ON : USB_SEND;
        unsigned count = service == GATE_SERVICE ? USB_SEND - GATE_ON : OUTPUT - USB_SEND + 1;
        field = first + wrapped(field-first, step, count);
    } else {
        fm1_irq_off();
        if (field == USB_SEND) send_gated = step > 0;
        else if (field == OUTPUT) {
#if COMPUTE_ADAPTIVE
            unsigned desired = step > 0 ? m3_load() | LOAD_REAMP : m3_load() & ~LOAD_REAMP;
            if (m3_admit(desired)) reamp = step > 0;
#else
            if (step < 0 || m3_admit(m3_load() | LOAD_REAMP)) reamp = step > 0;
#endif
        } else {
            unsigned *value = field == THRESHOLD ? &gate.threshold :
                              field == ATTACK ? &gate.attack : &gate.release;
            unsigned limit = field == THRESHOLD ? GATE_THRESHOLDS : GATE_CHOICES;
            if (step > 0 && *value + 1 < limit) ++*value;
            if (step < 0 && *value) --*value;
        }
        fm1_irq_on();
    }
    panel_dirty = 1;
}

static void panel_push(void)
{
    if (page == TUNER) panel_home();
#if COMPUTE_M5
    else if (page == PLAY && service >= FX_SERVICE) panel_effect_open(service-FX_SERVICE);
    else if (page == FX_VIEW || page == FX_EDIT) {
        if (fx_live.slot[fx_selected]->image[32]) page = page == FX_VIEW ? FX_EDIT : FX_VIEW;
    }
#if COMPUTE_ADAPTIVE
    else if (service == LATENCY_SERVICE && page == PLAY) {
        field = LATENCY_MODE;
        page = SETTINGS;
    } else if (service == LATENCY_SERVICE && page == SETTINGS) {
        latency_edit = latency_index();
        limit_edit = dsp_limit;
        page = EDIT_VALUE;
    } else if (service == LATENCY_SERVICE && page == EDIT_VALUE) {
        set_latency(latency_modes[latency_edit], limit_edit);
        page = SETTINGS;
    }
#endif
    else if (page == PLAY && service == CPU_SERVICE) page = CPU_VIEW;
    else if (page == CPU_VIEW) {
        fm1_irq_off();
        dma_meter = (DmaMeter){.fault_base = dma.stats ? dma.stats->faults : 0};
        fm1_irq_on();
    }
#endif
    else if (page == PLAY && service == TUNER_SERVICE) panel_open_tuner();
    else if (page == PLAY) {
        field = service == GATE_SERVICE ? GATE_ON : USB_SEND;
        page = SETTINGS;
    } else if (page == SETTINGS && field == GATE_ON) panel_gate_toggle();
    else page = page == SETTINGS ? EDIT_VALUE : SETTINGS;
    panel_dirty = 1;
}

// Single foot actions occur on release, so a chord cannot edit a parameter.
// Consume all its release edges before rearming. HOME alone opens the tuner;
// entering ROM requires a separate two-key hold.
static int panel_buttons(unsigned keys, uint32_t ticks)
{
    static unsigned previous, stable, foot_chord, home_fired, rom_chord;
    static uint32_t feet_since, home_since, rom_since;
    if (keys != previous) { previous = keys; return 0; }
    unsigned down = keys & ~stable, up = stable & ~keys;
    stable = keys;
    if ((keys & ROM_KEYS) == ROM_KEYS) {
        if (!rom_chord) { rom_since = ticks; rom_chord = 1; }
        return ticks - rom_since >= 2000000u * FM1_TICKS_PER_US;
    }
    if (rom_chord) {
        if (!(keys & ROM_KEYS)) rom_chord = 0;
        return 0;
    }
    if ((keys & FEET) == FEET) {
        if (!foot_chord) { feet_since = ticks; foot_chord = 1; }
        if (foot_chord == 1 && ticks - feet_since >= 700000u * FM1_TICKS_PER_US) {
            if (page == TUNER) panel_home(); else panel_open_tuner();
            foot_chord = 2;
        }
        return 0;
    }
    if (foot_chord) {
        if (!(keys & FEET)) foot_chord = 0;
        up &= ~FEET;
    }
    if (down & KEY_HOME) { home_since = ticks; home_fired = 0; }
    if ((keys & KEY_HOME) && !home_fired && ticks - home_since >= 700000u * FM1_TICKS_PER_US) {
        home_fired = 1;
        if (page != TUNER) panel_open_tuner();
    }
    if ((up & KEY_HOME) && !home_fired) panel_home();
    if (down & KEY_PUSH) panel_push();
    if (up & KEY_FX) {
        if (page == TUNER) panel_home(); else panel_gate_toggle();
    }
    if (up & FEET) {
        if (page == TUNER) panel_home();
#if COMPUTE_M5
        else if ((up & FOOT_DOWN) && fx_live.slot[fx_selected]) {
            fx_toggle(fx_selected);
            panel_dirty = 1;
        } else if ((page == FX_VIEW || page == FX_EDIT) && (up & FOOT_UP)) {
            if (fx_live.slot[fx_selected ^ 1]) panel_effect_open(fx_selected ^ 1);
        }
#endif
        else panel_turn(up & FOOT_UP ? 1 : -1);
    }
    return 0;
}

static int panel_poll(void)
{
    uint32_t position = enc_position;
    int32_t delta = (int32_t)(position - enc_seen);
    enc_seen = position;
    while (delta) {
        int step = delta > 0 ? 1 : -1;
        panel_turn(step);
        delta -= step;
    }
    unsigned keys = (FM1_PR(FM1_PA, FM1_IN) ^ idle_pa) & 15;
    if ((FM1_PR(FM1_PH, FM1_IN) ^ idle_ph) & ((1u << 4) | (1u << 6))) keys |= KEY_PUSH;
    return panel_buttons(keys, fm1_ticks());
}

static void panel_line(unsigned y, const char *text)
{
    lcd_rect(8, y, 232, LCD_FONT_HEIGHT, BLK);
    lcd_text(8, y, text, WHT, BLK, 1);
}

static void panel_pitch(void)
{
    static const char *const names[] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    int note = tuning && m3_available() ? tuner.note : -1;
    int cents = tuner.cents;
    shown_note = note;
    shown_cents = cents;
    char label[12] = "--", offset[16] = "";
    if (note >= 0) {
        char *end = label;
        const char *name = names[note % 12];
        while (*name) *end++ = *name++;
        number(end, note / 12 - 1);
        offset[0] = cents < 0 ? '-' : '+';
        end = number(offset + 1, cents < 0 ? -cents : cents);
        *end++ = ' '; *end++ = 'c'; *end = 0;
    }
    lcd_rect(8, 69, 151, 42, BLK);
    lcd_text(8, 69, label, note >= 0 && cents > -5 && cents < 5 ? GRN : WHT, BLK, 2);
    const char *status = !m3_available() ? "Mode limit" : !tuning ? "Load limit" :
                         note < 0 ? "Listening" : offset;
    lcd_text(note < 0 ? 58 : 91, 81, status, WHT, BLK, 1);
    // Reference meter geometry: two horizontal pixels per cent around A4=440.
    lcd_rect(18, 113, 204, 14, BLK);
    lcd_rect(18, 116, 204, 8, 0x4208);
    lcd_rect(119, 113, 2, 14, WHT);
    if (note >= 0) {
        int x = 120 + 2*cents;
        if (x < 22) x = 22;
        if (x > 216) x = 216;
        lcd_rect(x-3, 115, 7, 10, cents > -5 && cents < 5 ? GRN : YEL);
    }
}

static const char *panel_value(void)
{
    switch (field) {
#if COMPUTE_ADAPTIVE
    case LATENCY_MODE: return latency_labels[page == EDIT_VALUE ? latency_edit : latency_index()];
    case DSP_LIMIT: {
        static char text[6];
        char *end = number(text, page == EDIT_VALUE ? limit_edit : dsp_limit);
        *end++ = '%';
        *end = 0;
        return text;
    }
#endif
    case GATE_ON: return gate.enabled ? "On" : "Off";
    case THRESHOLD: {
        if (!gate.threshold) return "AUTO";
        static char label[12];
        unsigned magnitude = -GATE_MIN_DB - (gate.threshold - 1) * GATE_STEP_DB;
        label[0] = '-';
        char *end = number(label + 1, magnitude);
        const char *unit = " dBFS";
        while ((*end++ = *unit++)) {}
        return label;
    }
    case ATTACK: return gate_attack_label[gate.attack];
    case RELEASE: return gate_release_label[gate.release];
    case USB_SEND: return send_gated ? "Post gate" : "Raw DI";
    default: return reamp ? "USB return" : "Analog";
    }
}

#if COMPUTE_M5
// Peak rounds up and gap rounds down. Limit screen width even on a stalled run.
static void panel_time(char *out, uint32_t us, unsigned valid)
{
    if (!valid) { memcpy(out, "--", 3); return; }
    if (us > 9999) { memcpy(out, ">9999 us", 9); return; }
    memcpy(number(out, us), " us", 4);
}
#endif

// Keep CLIP, build ID, DMA mode and fault counts visible on every page.
static void panel_render(int diagnostics)
{
    static unsigned painted = ~0u;
    static unsigned last_service = ~0u;
    static int last_diagnostics = -1;
    int changed_page = painted != page;
#if COMPUTE_M5
    // A replacement may keep the same slot and page but change every label.
    if (page == FX_VIEW || page == FX_EDIT) changed_page = 1;
#endif
    if (changed_page) {
        lcd_rect(8, 46, 232, 21, BLK);
        lcd_rect(8, 67, 152, 64, BLK);
#if COMPUTE_M5
        lcd_rect(160, 94, 80, 37, BLK);
#else
        lcd_rect(160, 102, 72, 29, BLK);
#endif
        if (page == TUNER) {
            lcd_rect(8, 46, 224, 21, GRN);
            lcd_text(12, 46, "TUNER", BLK, GRN, 1);
            lcd_text(143, 46, "A4 = 440", BLK, GRN, 1);
        }
#if COMPUTE_M5
        else if (page == FX_VIEW || page == FX_EDIT) {
            const uint8_t *name = fx_live.slot[fx_selected]->image + 40;
            char title[24];
            unsigned i = 0;
            while (name[i]) { title[i] = name[i]; ++i; }
            title[i] = 0;
            // Optional category follows the name terminator within the same field.
            if (i+1 < 20 && fx_label(name+i+1, 19-i)) {
                title[i] = ' '; title[i+1] = '/'; title[i+2] = ' ';
                unsigned j = i+1;
                do { title[j+2] = name[j]; } while (name[j++]);
            }
            lcd_text(8, 47, title, WHT, BLK, 1);
        }
#endif
        else lcd_text(8, 47, page == PLAY ? "Master" : panel_service_name(), WHT, BLK, 1);
        painted = page;
    }
#if COMPUTE_M5
    if (page == CPU_VIEW) {
        fm1_irq_off();
        DmaMeter sample = dma_meter;
        fm1_irq_on();
        char peak[24] = "Peak ";
        panel_time(peak+5, sample.peak / FM1_TICKS_PER_US + !!(sample.peak % FM1_TICKS_PER_US), sample.have_peak);
        lcd_rect(8, 69, 152, LCD_FONT_HEIGHT, BLK);
        lcd_text(8, 69, peak, WHT, BLK, 1);
        if (!diagnostics) {
            char gap[24] = "Gap est ";
            panel_time(gap+8, sample.gap / FM1_TICKS_PER_US, sample.have_gap);
            panel_line(196, gap);
        }
    }
    if (page == FX_VIEW || page == FX_EDIT) {
        const FxInstance *inst = fx_live.slot[fx_selected];
        const char *mode = (fx_live.enabled & (1u << fx_selected)) ? "Active" : "Bypassed";
        char mode_line[] = "1  Bypassed";
        mode_line[0] += fx_selected;
        for (unsigned i = 0; (mode_line[3+i] = mode[i]); ++i) {}
        lcd_text(8, 69, mode_line, WHT, BLK, 1);
        if (inst->image[32]) {
            const uint8_t *param = fx_param(inst->image, fx_field);
            char line[20];
            unsigned i = 0;
            while (param[i]) { line[i] = param[i]; ++i; }
            line[i++] = ' ';
            number(line+i, inst->value[fx_field]);
            lcd_text(8, 96, line, page == FX_EDIT ? YEL : WHT, BLK, 1);
        }
    }
#endif
    if (page == TUNER) panel_pitch();
    if (page == SETTINGS || page == EDIT_VALUE) {
        lcd_rect(8, 69, 151, 59, BLK);
        lcd_text(8, 69, fields[field], WHT, BLK, 1);
        lcd_text(8, 96, panel_value(), page == EDIT_VALUE ? YEL : WHT, BLK, 1);
    }
    if (page != CPU_VIEW && !diagnostics && (changed_page || last_service != service || diagnostics != last_diagnostics))
        panel_line(196, page == PLAY ? panel_service_name() : page == TUNER ? "Play a note" :
#if COMPUTE_M5
                        page == FX_VIEW || page == FX_EDIT ? "Down: bypass   Up: slot" :
#endif
                        page == SETTINGS ? "Turn: select" : "Turn: adjust");
#if COMPUTE_M5
    if (page == PLAY || page == CPU_VIEW) {
        char load_line[24] = "CPU0 ";
        char *end = load_line + 5;
        if (cpu0_percent < 0) { *end++ = '-'; *end++ = '-'; }
        else end = number(end, (unsigned)cpu0_percent);
        memcpy(end, "%  CPU1 0%", sizeof "%  CPU1 0%");
#if COMPUTE_ADAPTIVE
        if (page == CPU_VIEW && m3_available()) {
            fm1_irq_off();
            DmaMeter run = dma_meter;
            fm1_irq_on();
            unsigned window = run.shortest_window ? run.shortest_window : dma.mode->period_ticks;
            unsigned free_ticks = run.peak < window ? window - run.peak : 0;
            char dsp[32] = "DSP ";
            if (run.have_peak) {
                // Saturate only the display for an exceptionally late interrupt.
                unsigned ticks = run.peak > 10 * window ? 10 * window : run.peak;
                char *end = number(dsp+4, ticks * 100 / window);
                memcpy(end, "% free ", 7);
                end = number(end+7, free_ticks / FM1_TICKS_PER_US);
                memcpy(end, " us", 4);
            } else {
                memcpy(dsp+4, "est ", 4);
                char *end = number(dsp+8, 100-adaptive_headroom);
                memcpy(end, "%", 2);
            }
            panel_line(96, dsp);
        } else
#endif
        panel_line(page == PLAY ? 218 : 96, load_line);
    }
#if COMPUTE_ADAPTIVE
    if (page == CPU_VIEW || adaptive_warning) panel_line(218, adaptive_reason);
    else
#endif
    if (page != PLAY)
#endif
    if (changed_page)
        panel_line(218, page == PLAY ? "PARA: open  Feet: tuner" : page == TUNER ? "Any switch: close" :
#if COMPUTE_M5
                        page == CPU_VIEW ? "Push reset  HOME back" :
                        page == FX_VIEW ? "PARA: select / edit" : page == FX_EDIT ? "PARA: adjust / set" :
#endif
                        page == SETTINGS ? "Push: edit  HOME: back" : "Push: set  HOME: back");
    last_service = service;
    last_diagnostics = diagnostics;
    panel_dirty = 0;
}
