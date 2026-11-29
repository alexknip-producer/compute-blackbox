// SPDX-License-Identifier: GPL-3.0-only
// The Black Box FX and footswitch inputs use PA0, PA2 and PA3.
static unsigned panel_idle, panel_stable, panel_previous;
static unsigned edit_release, panel_dirty = 1;

static int shown_note, shown_cents;

static void panel_init(void)
{
    unsigned keys = 13;
    FM1_PR(FM1_PA, FM1_DIR) |= keys;
    FM1_PR(FM1_PA, FM1_DIE) |= keys;
    FM1_PR(FM1_PA, FM1_PU) |= keys;
    fm1_delay_ms(20);
    panel_idle = FM1_PR(FM1_PA, FM1_IN) & keys;
}

static void panel_poll(void)
{
    unsigned keys = (FM1_PR(FM1_PA, FM1_IN) ^ panel_idle) & 13;
    if (keys != panel_previous) { panel_previous = keys; return; }
    unsigned pressed = keys & ~panel_stable;
    panel_stable = keys;
    if (!pressed || !m3_available()) return;
    fm1_irq_off();
    if (pressed & 1) {
        gate.enabled ^= 1;
        gate.gain = 1.f; // enter from the current bypass level
    }
    unsigned *setting = edit_release ? &gate.release : &gate.attack;
    if ((pressed & 4) && *setting + 1 < GATE_CHOICES) ++*setting;
    if ((pressed & 8) && *setting) --*setting;
    fm1_irq_on();
    panel_dirty = 1;
}

static void panel_render(void)
{
    lcd_rect(8, 196, 232, LCD_FONT_HEIGHT, BLK);
    if (tuning) {
        static const char *const names[] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
        char reading[24] = "Tuner  --";
        if (tuner.note >= 0) {
            char *end = reading + 7;
            const char *name = names[tuner.note % 12];
            while (*name) *end++ = *name++;
            end = number(end, tuner.note / 12 - 1);
            *end++ = ' ';
            *end++ = tuner.cents < 0 ? '-' : '+';
            end = number(end, tuner.cents < 0 ? -tuner.cents : tuner.cents);
            *end++ = 'c'; *end = 0;
        }
        lcd_text(8, 196, reading, YEL, BLK, 1);
        shown_note = tuner.note;
        shown_cents = tuner.cents;
        panel_dirty = 0;
        return;
    }
    lcd_text(8, 196, edit_release ? "Release" : "Attack", WHT, BLK, 1);
    lcd_text(90, 196, edit_release ? gate_release_label[gate.release] :
             gate_attack_label[gate.attack], YEL, BLK, 1);
    panel_dirty = 0;
}
