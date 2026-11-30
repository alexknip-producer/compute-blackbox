// SPDX-License-Identifier: GPL-3.0-only
// Numeric labels are printable ASCII. The caller owns a cache large enough for
// the complete label and clears it whenever the underlying page is repainted.
static void lcd_update_text(unsigned x, unsigned y, const char *label, char *cache,
                            uint16_t fg, uint16_t bg, unsigned scale)
{
    unsigned old_x = x;
    const char *old = cache;
    for (const char *s = label; *s; ++s) {
        unsigned w = font_width[(unsigned)*s - 32] * scale;
        if (old_x != x || *old != *s) {
            char glyph[2] = {*s, 0};
            lcd_text(x, y, glyph, fg, bg, scale);
        }
        x += w;
        if (*old) old_x += font_width[(unsigned)*old++ - 32] * scale;
    }
    while (*old) old_x += font_width[(unsigned)*old++ - 32] * scale;
    if (old_x > x) lcd_rect(x, y, old_x - x, LCD_FONT_HEIGHT * scale, bg);
    while ((*cache++ = *label++)) {}
}
