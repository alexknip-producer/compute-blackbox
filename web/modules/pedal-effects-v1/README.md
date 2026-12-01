# COMPUTE LLFX library

Open **LLFX library** in the editor to download any package. With the pedal connected, **Install / update** writes the selected module to Flash. Select it under **Installed on pedal** and choose **Add to chain**. [Open the editor](https://alexknip-producer.github.io/compute-blackbox/editor.html#library)

| Category | Modules |
| --- | --- |
| Amp | [NAM Layer Split](NAM-DUAL.llfx) (m8-nam-01+) · [RITMIK AMP v4](ritmik-amp.llfx) · SLO-100 Overdrive lead · LLFX 1.4 · requires `m8-llfx-04` or later |
| Cabinet | [CAB IR](CAB-IR.llfx) · [IR files](ir/), [CAB OPEN](CAB-OPEN.llfx) |
| Delay | [DIGITAL DELAY v6 (tempo sync)](DIGITAL-DELAY-TEMPO.llfx), [REVERSE DELAY](reverse-delay.llfx) |
| Drive | [Tommy Overdrive](tommy.llfx), [Ampere Distiortion](ampere.llfx), [PERCOLATOR](percolator.llfx), [KENTAUR](KENTAUR.llfx), [MUFF PRO](muff-pro.llfx), [TRIANGLE MUFF](triangle-muff.llfx) |
| Dynamics | [ORANGE SQUEEZER](orange-squeezer.llfx), [SQUASH](squash.llfx) |
| EQ | [PARAMETRIC EQ](parametric-eq.llfx), [GRAPHIC 5](graphic-5.llfx), [GRAPHIC 10](graphic-10.llfx), [STUDIO EQ](studio-eq.llfx) · LLFX 1.4 · requires `m8-llfx-04` or later |
| Glitch | [GLITSCHMASCHINE v4](glitschmaschine.llfx) · LLFX 1.4 · requires host controls in `m8-tempo-01` or later |
| Modulation | [CE CHORUS](ce-chorus.llfx), [DIMENSION](dimension.llfx), [MISTRESS](MISTRESS.llfx), [PHASE 90](phase-90.llfx), [SMALL STONE](small-stone.llfx), [UNI-VIBE](uni-vibe.llfx) |
| Pitch | [POLYHARM](polyharm.llfx), [POLY OCTAVE](poly-octave.llfx), [POLY PITCH](poly-pitch.llfx) |
| Reverb | [AMBIENT](ambient.llfx), [CATHEDRAL](cathedral.llfx), [GATED](gated.llfx), [HALL](hall.llfx), [PLATE](plate.llfx), [ROOM](room.llfx), [SCHWARZLOCH v4](schwarzloch.llfx), [SHIMMER](shimmer.llfx), [SPRING](spring.llfx) |
| SFX | [NEBELMASCHINE](nebelmaschine.llfx) · independent Dry and Wet · [Source and controls](https://github.com/alexknip-producer/compute-blackbox/tree/m3-development-48k/modules/pedal-effects/nebelmaschine) · [GPL v3](../../LICENSE.txt) |
| Synth | [STIMMASCHINE](stimmaschine.llfx), [CHURCH ORGAN](church-organ.llfx) |

All current delays and reverbs require `m8-tails-01` or later. Dry and Wet each range from mute to +6 dB. Mute Dry for a fully wet output. Tails defaults to On and lets the existing repeats or reverb decay after bypass. Off cuts the return and starts fresh on reactivation. Digital Delay and the nine reverbs in this collection use the CPU1 wet worker.

CAB OPEN runs six OpenPocket speaker models on CPU0 and includes a DI setting. [Model controls](../../../modules/pedal-effects/cab-open/)

The editor reads the GitHub catalog on startup and on **Refresh catalog**. To verify the packages locally, run `sha256sum -c SHA256SUMS` in this directory. [Catalog](../catalog.json) · [Module sources](../../../modules/) · [Publishing](../../../docs/LLP.md) · [Credits](../../../NOTICE.md) · [KENTAUR license](KENTAUR-LICENSE.txt)
