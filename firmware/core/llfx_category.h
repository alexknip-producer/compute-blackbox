// SPDX-License-Identifier: GPL-3.0-only
#include "categories.h"

// The category follows the first NUL in the 20-byte LLFX display field.
static unsigned llfx_category(const uint8_t display[20])
{
    unsigned start=0, end;
    while (start<20 && display[start]) ++start;
    if (start==20) return LLFX_CAT_FX;
    ++start;
    while (start<20 && display[start]==' ') ++start;
    for (end=start;end<20 && display[end]>=32 && display[end]<=126;++end) {}
    while (end>start && display[end-1]==' ') --end;
    for (unsigned i=0;i<sizeof llfx_category_aliases/sizeof *llfx_category_aliases;++i) {
        const char *alias=llfx_category_aliases[i].text;
        if (llfx_category_aliases[i].length!=end-start) continue;
        unsigned n=0;
        for (;n<end-start;++n) {
            unsigned c=display[start+n];
            if (c>='a' && c<='z') c+='A'-'a';
            if (c!=(unsigned char)alias[n]) break;
        }
        if (n==end-start) return llfx_category_aliases[i].category;
    }
    return LLFX_CAT_FX;
}
