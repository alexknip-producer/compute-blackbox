// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "llfx.h"

enum { LLFX_MIDI_USB=0, LLFX_MIDI_BLE, LLFX_MIDI_SYSTEM, LLFX_MIDI_MODULE, LLFX_MIDI_SOURCES };
enum { LLFX_MIDI_MAX_BYTES=32, LLFX_MIDI_BLOCK_EVENTS=4, LLFX_MIDI_BUS_MAX=15,
       LLFX_MIDI_BUS=16, LLFX_MIDI_PORT_BYTES=LLFX_SNAPSHOT32_PORT_BYTES+sizeof(void *) };

typedef struct {
    uint32_t frame;
    uint8_t source, port, length, reserved;
    uint8_t bytes[LLFX_MIDI_MAX_BYTES];
} LlfxMidiEvent;

typedef struct {
    uint8_t destination, offset, length, reserved;
    uint8_t bytes[LLFX_MIDI_MAX_BYTES];
} LlfxMidiOutput;

// A velocity of zero releases the voice. Change strike to articulate the same key.
typedef struct {
    uint16_t bend;
    uint8_t note, velocity, channel, ports, strike, reserved;
} LlfxMidiVoice;

typedef struct {
    uint32_t frame;
    uint8_t frames, count, reset, capacity;
    uint8_t written;
    LlfxMidiEvent input[LLFX_MIDI_BLOCK_EVENTS];
    LlfxMidiOutput output[LLFX_MIDI_BLOCK_EVENTS];
    // Available only with midi_voice metadata. The host supplies the last
    // delivered voice on each port and accepts one latest desired state.
    LlfxMidiVoice desired, delivered[2];
    uint8_t connected, voice_reset, slot;
} LlfxMidiBlock;

static inline LlfxMidiBlock *llfx_midi(const uint8_t *parameters)
{
    LlfxMidiBlock *block;
    __builtin_memcpy(&block,parameters+LLFX_SNAPSHOT32_PORT_BYTES,sizeof block);
    return block;
}

static inline unsigned llfx_midi_offset(const LlfxMidiBlock *block,const LlfxMidiEvent *event)
{
    int32_t delta=(int32_t)(event->frame-block->frame);
    return delta<=0 || !block->frames ? 0 :
           (unsigned)delta<block->frames ? (unsigned)delta : (unsigned)block->frames-1;
}

// Returns zero when the per-block budget is exhausted. The router validates
// the complete message and destination again before committing it.
static inline int llfx_midi_send(LlfxMidiBlock *block,unsigned destination,unsigned offset,
                                 const uint8_t *bytes,unsigned length)
{
    if (!block || block->written>=block->capacity || block->written>=LLFX_MIDI_BLOCK_EVENTS ||
        !length || length>LLFX_MIDI_MAX_BYTES ||
        (destination>LLFX_MIDI_BLE && (destination<=LLFX_MIDI_BUS || destination>LLFX_MIDI_BUS+LLFX_MIDI_BUS_MAX)) ||
        offset>=block->frames) return 0;
    LlfxMidiOutput *out=&block->output[block->written++];
    out->destination=destination;
    out->offset=offset;
    out->length=length;
    for (unsigned i=0;i<length;++i) out->bytes[i]=bytes[i];
    return 1;
}
