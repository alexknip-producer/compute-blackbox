# GLITSCHMASCHINE

A stereo glitch, stutter and freeze effect for COMPUTE. Load the local package into a slot, or install it in Flash for preset recall. Requires `m8-tempo-01` or a later firmware with LLFX 1.4 and host controls. [Installable module](../../../web/modules/pedal-effects-v1/glitschmaschine.llfx)

The module uses the GLX category tag for the acid-lime effect color on the pedal. Install the updated module to apply it to an existing setup. To switch the whole effect on or off on m8-live-05 or later, select its slot in CHAIN and tap PARA. On earlier firmware, open the slot menu and select Bypass. The assigned footswitch controls the freeze while the slot is on.

| Latch | Mode | Playing the effect |
|---|---|---|
| Off | Either | Auto. Frame sets the capture interval. Density is the probability of playing a freeze for that interval. At zero the wet lane carries live input with Degrade. |
| Left or Right | Momentary | Hold the assigned switch to repeat the last Grain of input. Release to return to live audio. |
| Left or Right | Latch | The first hold freezes the input. The next hold releases it. With Latch Mute on, Dry cuts and returns on the first sample of the corresponding LLFX block. Mix still controls the wet level, so Mix at zero gives silence during the latch. |

COMPUTE sends the press immediately after debounce and clears the held state on release. A short tap retains the pedal's preset or scene navigation. Left maps to DOWN and Right to UP. Both switches together retain the tuner gesture. Auto ignores Latch Mute. [Host controls](../../../sdk/llfx/README.md#preset-tempo-and-footswitch-input)

## Timing and sound

**Sync, Grain and Frame.** Each timing choice shows milliseconds followed by a musical division. At the default Grain setting, `32 1/4T` plays 32 ms in MS mode and 1/4T in BPM mode. Grain spans 0.125–768 ms, Frame spans 1–6144 ms. Both offer all 24 straight, triplet (T) and dotted (D) divisions from 1/128 to 1/1. A dotted whole note lasts 12 seconds at 30 BPM. The effect follows the preset's effective Master BPM, including MIDI clock when enabled. The host supplies tempo only. The local Frame clock starts when Auto is selected. A tempo change preserves the elapsed fraction of the current Frame and updates the next grain repeat.

**Random** sets both the chance of choosing another length at a repeat and how far it can move in the ordered Grain choices. Random affects Grain duration only. Degrade follows its own setting, and Density and Chaos draw from independent random sequences. BPM lengths stay on named divisions at every Random setting. **Chaos** can reverse, skip, offset, halve or double the read speed of a repeat while its rhythmic duration stays fixed. **Clicks** defaults to On for hard splices, including when loading older presets. Off smooths wet capture, wrap and release transitions for up to 1 ms (shorter for tiny grains). Latch Mute still cuts and restores Dry immediately. **Shape** sets the grain envelope. Higher values extend smooth attack and release ramps on the grain itself.

**Degrade** reduces bit depth and holds samples on the wet lane, including while the input is live. **Destroy** requantizes and attenuates the frozen samples after reading them. Each pass hears the previous pass's damage. Fresh captures still use the original rolling input. **Mix** blends current Dry and Wet. **Volume** sets the output level after Mix. Existing preset values 0–100 keep their original gain (100 is 0 dB). The next twelve steps add 1 dB each, up to +12 dB (3.98×). Peaks above digital full scale clip.

For continuous light degradation, set Latch to Off, Density to zero and bring up Degrade. For a pitched stutter, select MS, set Grain below 1 ms and hold a switch with Shape and Chaos at zero. For a disintegrating freeze, select Latch mode, turn up Destroy and engage the assigned switch.

## Storage and verification

The synchronous CPU0 entry processes native 48 kHz stereo at DMA8 or DMA16. Each input frame contributes to the current dry output. The module uses 64,032 bytes of private state, leaving 189,920 bytes of the shared LLFX arena. It requests zero latency and uses no worker, FFT or oversampling.

The rolling window holds 800 ms, covering all MS grains. The latest 53.3 ms uses stereo PCM16. Earlier audio uses the same four-frame stereo reconstruction as v2. A capture shares pages with the recorder until either side writes to them. Each copy handles 32 bytes. For longer divisions the read loop halves the selected duration until the fragment fits. At 30 BPM a dotted whole note spans 12 seconds and plays a 750 ms fragment sixteen times. The envelope, Random and Chaos still advance on the selected division. A held freeze can repeat indefinitely while fresh input continues to arrive.

Build with `make glitschmaschine`. Run `make glitschmaschine-test glitschmaschine-host-test` with the pinned JieLi toolchain. Tests compare packaged instructions with host C at both block sizes and exercise timing, press counters, hard dry mute, overlapping captures, 48 kHz alternating samples, a twelve-second freeze, Flash recall, scene masks and editor fields. Hardware IRQ headroom and physical switch response require a pedal.

The wrapping read phase and loop point follow Mutable Instruments Clouds. The independent Grain and Frame controls follow the Grain Strain concept. [Clouds LoopingSamplePlayer](https://github.com/pichenettes/eurorack/blob/master/clouds/dsp/looping_sample_player.h) · [Clouds MIT notice](../../../LICENSES/Clouds-MIT.txt) · [Full Bucket Grain Strain](https://www.fullbucket.de/music/grainstrain.html)
