// SPDX-License-Identifier: GPL-3.0-only
#include "midi.h"
#include "note.h"

typedef struct {
    PitchDetector detector;
    NoteEngine note;
    LlfxMidiVoice target;
    unsigned gesture_frames, held, down, consumed, cancel, configuration;
    unsigned last_strike, last_bend, instrument, transpose;
} Tracker;
_Static_assert(sizeof(Tracker)==2720,"update the manifest when tracker RAM changes");

enum { INSTRUMENT, RESPONSE, SENSITIVITY, VELOCITY, BEND, CHANNEL, OUTPUT, LATCH, DRY, PEDAL_HOLD, TRANSPOSE };
enum { TRANSPOSE_ZERO=24 };
#define MODULE_ID 0x4d494454u

static int current(const NoteEngine *n,unsigned response)
{
    float threshold=response==0 ? .78f : response==1 ? .84f : .90f;
    if (!n->recognized || !n->fresh || n->confidence<threshold) return 0;
    float period_ms=1000.f/440.f*eb_expf((69.f-n->pitch)*(LN2_F/12.f));
    return n->ms-n->last_good<larger(12,2.f*period_ms+5);
}

static void pedal(Tracker *s,const uint8_t *p,const LlfxMidiBlock *m,unsigned frames)
{
    unsigned down=llfx_foot_held(p,LLFX_FOOT_UP);
    unsigned cfg=p[CHANNEL]|(p[OUTPUT]<<5)|(p[LATCH]<<7)|(p[BEND]<<8);
    if ((m && m->voice_reset) || s->cancel!=p[LLFX_HOLD_CANCEL] || cfg!=s->configuration) {
        s->held=0;
        s->consumed=down;
        s->gesture_frames=0;
        s->cancel=p[LLFX_HOLD_CANCEL];
        s->configuration=cfg;
        s->target.velocity=0;
        ++s->target.strike;
        if (m && m->voice_reset) {
            // A paused instance may resume after an arbitrarily long silence.
            reset_note(&s->note);
            forget_pitch(&s->detector);
        }
    }
    int toggle=0;
    if (down) {
        if (s->gesture_frames<14400) s->gesture_frames+=frames;
        if (!s->consumed && (p[LATCH] ? s->gesture_frames>=14400 : !s->down)) {
            s->consumed=1;
            toggle=1;
        }
    } else {
        toggle=!p[LATCH] && s->held;
        s->consumed=s->gesture_frames=0;
    }
    s->down=down;
    if (!toggle) return;
    if (s->held) {
        s->held=0;
        s->target.velocity=0;
        ++s->target.strike;
        s->note.velocity=dynamics(&s->note,p[VELOCITY],0);
        if (!current(&s->note,p[RESPONSE])) s->note.recognized=0;
    } else if (m) {
        unsigned mask=(p[OUTPUT]==2 ? 3u : 1u<<p[OUTPUT]) & m->connected;
        for (unsigned port=0;port<2;++port) {
            if ((mask&(1u<<port)) && m->delivered[port].velocity) {
                s->target=m->delivered[port];
                s->target.ports=mask;
                s->held=1;
                break;
            }
        }
    }
}

static void voice(Tracker *s,const uint8_t *p)
{
    if (s->held) return;
    NoteEngine *n=&s->note;
    LlfxMidiVoice *v=&s->target;
    v->ports=p[OUTPUT]==2 ? 3 : 1u<<p[OUTPUT];
    v->channel=p[CHANNEL]-1;
    int shift=(int)p[TRANSPOSE]-TRANSPOSE_ZERO;
    int key=(int)n->recognized+shift;
    if (!n->recognized || key<0 || key>127) {
        v->velocity=0;
        v->bend=8192;
        return;
    }
    unsigned range=p[BEND]==2 ? 12 : p[BEND]*2;
    int attack=s->last_strike!=n->strike;
    float pitch=n->pitch+shift;
    int replace=!v->velocity || attack || s->transpose!=p[TRANSPOSE] ||
                (!range && v->note!=key) || (range && absv(pitch-v->note)>range+.06f);
    if (replace) {
        ++v->strike;
        v->note=key;
        s->transpose=p[TRANSPOSE];
        v->velocity=p[VELOCITY] ? n->velocity : 100;
        s->last_strike=n->strike;
    }
    if (replace || n->ms-s->last_bend>=8) {
        int bend=8192;
        if (range) bend=(int)smaller(16383,larger(0,8192.f+8192.f*(pitch-v->note)/range));
        if (replace || absv(bend-(int)v->bend)>=8 || !range) v->bend=bend;
        s->last_bend=n->ms;
    }
}

static void readouts(const Tracker *s,LlfxMidiBlock *m)
{
    for (unsigned j=0;j<m->count;++j) {
        const LlfxMidiEvent *e=&m->input[j];
        const uint8_t *b=e->bytes;
        if (e->source!=LLFX_MIDI_USB || (e->length!=12 && e->length!=13) ||
            b[0]!=0xf0 || b[1]!=0x7d || b[2]!=76 || b[3]!=68 || b[4]!=1 ||
            b[e->length-1]!=0xf7 || (e->length==13 && b[11]!=m->slot)) continue;
        unsigned i=0;
        for (;i<5;++i) if (b[6+i]!=((MODULE_ID>>(7*i))&127)) break;
        if (i!=5) continue;
        uint8_t reply[23];
        for (i=0;i<11;++i) reply[i]=b[i];
        reply[4]=3;
        const NoteEngine *n=&s->note;
        unsigned hz10=n->recognized ? (unsigned)(4400.f*eb_expf((n->pitch-69.f)*(LN2_F/12.f))+.5f) : 0;
        reply[11]=m->slot;
        reply[12]=n->recognized;
        reply[13]=hz10&127; reply[14]=(hz10>>7)&127; reply[15]=hz10>>14;
        reply[16]=n->recognized ? n->velocity : 0;
        reply[17]=(unsigned)(100.f*n->confidence+.5f);
        reply[18]=s->held;
        reply[19]=s->target.channel+1;
        reply[20]=s->target.ports&m->connected;
        reply[21]=s->held ? s->target.note : 0;
        reply[22]=0xf7;
        llfx_midi_send(m,LLFX_MIDI_USB,0,reply,sizeof reply);
        break;
    }
}

void llfx_process(void *state,const uint8_t *p,int32_t *stereo,unsigned frames)
{
    Tracker *s=state;
    LlfxMidiBlock *m=llfx_midi(p);
    const int32_t *raw=llfx_raw_input(p);
    if (s->instrument!=p[INSTRUMENT]) {
        s->instrument=p[INSTRUMENT];
        forget_pitch(&s->detector);
        reset_note(&s->note);
    }
    pedal(s,p,m,frames);
    float dry=p[DRY]*.01f;
    for (unsigned i=0;i<frames;++i) {
        int32_t in=raw ? (llfx_raw_input_sample(raw,i,0)+llfx_raw_input_sample(raw,i,1))/2
                       : llfx_mono(stereo+2*i);
        float x=in*(1.f/8388608.f);
        envelope(&s->note,&s->detector,x,p[SENSITIVITY],p[INSTRUMENT]);
        Pitch found;
        if (detect(&s->detector,x,p[INSTRUMENT],&found))
            observe(&s->note,found,p[RESPONSE],p[VELOCITY]);
        if (p[DRY]!=100) {
            stereo[2*i]=(int32_t)(stereo[2*i]*dry);
            stereo[2*i+1]=(int32_t)(stereo[2*i+1]*dry);
        }
    }
    voice(s,p);
    if (m) {
        m->desired=s->target;
        if (m->count) readouts(s,m);
    }
}
