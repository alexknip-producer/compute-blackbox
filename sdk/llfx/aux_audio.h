// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "midi.h"
// Pointers are valid exclusively for the current call. A null endpoint is
// unavailable. A non-null input containing zeros is valid digital silence.
typedef struct { int32_t *send; const int32_t *input; unsigned send_valid; uint32_t frame; } LlfxAuxAudio;
enum { LLFX_AUX_PORT_BYTES=LLFX_MIDI_PORT_BYTES+sizeof(void *) };
static inline const LlfxAuxAudio *llfx_aux(const uint8_t *p)
{
    const LlfxAuxAudio *port;
    __builtin_memcpy(&port,p+LLFX_MIDI_PORT_BYTES,sizeof port);
    return port;
}
static inline void llfx_aux_set(uint8_t *p,const LlfxAuxAudio *port)
{
    __builtin_memcpy(p+LLFX_MIDI_PORT_BYTES,&port,sizeof port);
}
