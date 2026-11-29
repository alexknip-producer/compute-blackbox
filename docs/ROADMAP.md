# COMPUTE roadmap

Task 02 implements the M2 configuration, activation policy and measurement builds. **M2 is incomplete.** The six host configurations and their target packages passed. The 0.2.0 and 0.2.1 analog smoke tests failed on the reported pedal. Full qualification of the tagged M1 baseline and M2 matrix is **NOT RUN**. The normal image starts the original 44.1 kHz/DMA64 route. The adaptive qualification table is empty. [Results](DEVELOPMENT-STATE.md) · [Acceptance criteria](BENCH.md)

**Current decision.** Experimental M3 development proceeds at 48 kHz on the operator-tested pedal. Build with `make m3-dev` (DMA16). The integrated gate, chromatic tuner and duplex 44.1/48 kHz USB Audio passed host and package checks. Two 30-minute simulated clock-drift runs exercised MIDI and LCD alongside streaming. Formal M2 exit and M3 workload qualification remain **OPEN**. The public installer selects the complete experimental M3 build. The operator completed the integrated gate/bypass listening check with `Faults 0`. On m3-core-01 a HOME hold showed USB ROM RECOVERY during the tuner trial. The current m3-core-02 trial uses both footswitches for the silent tuner and PARA for service and threshold adjustment. Its physical trial is **NOT RUN**. M4 entry requires physical M3 exit. [Current handoff](HANDOFF.md) · [Test record](DEVELOPMENT-STATE.md#task-03-core-services)

**Historical Task 03 intake.** The normal M2 package, its manifest and the rollback files reproduced. All six rate/size rows lack a passing physical workload record. The operator now hears audio, can adjust Master and sees 44100 on the LCD. The photo shows RAW THRU with Faults 0 at 50% Master. The operator reports five clean starts with zero displayed faults. The operator deferred the tagged rollback check. The 48 kHz/DMA64 listening check returned a normal operator report with Faults 0 in the photo. The operator also reports normal sound on DMA32. The operator heard no clicks or dropouts on DMA16. The three source-relative return offsets are documented. RME calibration is deferred. The deferred bench run tests 48 kHz/DMA16 continuity for 30 minutes under idle and busy USB-MIDI with LCD updates. Physical timing and workload qualification remain open. Physical rollback and recovery remain open. The tagged baseline, rollback and M2 matrix then require bench qualification on the identified board. Use GPT-6.2 Astra / Extra High for clock, ownership and worst-case timing analysis. The M3 Gate, tuner and USB Audio/ASRC exit criteria are open. M4 entry awaits a physical M3 exit decision. USB Audio/BLE coexistence is open for M9. [Decision and missing records](DEVELOPMENT-STATE.md#task-03-entry-decision) · [Bench handoff](HANDOFF.md)

Model recommendations assume the following available choices:

- **GPT-6.2 Sol:** routine implementation, clear API work, UI and tests.
- **GPT-6.2 Astra:** complex architecture, real-time scheduling, firmware, executable loading and advanced DSP.

Reasoning effort is a suggested starting point, not a guarantee of success. Reassess it using actual results at each stage.

| Milestone | Main result | Recommended model | Effort |
|---|---|---|---|
| M0 — Foundation | Standalone repository, audit, build, documents | GPT-6.2 Sol | High |
| M1 — Minimal Audio | RAW THRU, new Master, Clip, stable DMA64 | GPT-6.2 Astra | High |
| M2 — Adaptive Latency | 48 kHz tests, DMA32/16, deadline analysis | GPT-6.2 Astra | Extra High |
| M3 — Core Services | Smart Gate, tuner, USB Audio/ASRC | GPT-6.2 Astra | High |
| M4 — LL Graph | Multi-input graph, routing, multicore scheduling | GPT-6.2 Astra | Extra High |
| M5 — LLFX Runtime | ABI, native loader, SDK, executable Gain | GPT-6.2 Astra | Extra High |
| M6 — Module Storage | Flash catalog, RAM manager, atomic installs | GPT-6.2 Astra | High |
| M7 — LLP Presets | New serialization, missing modules, graph restore | GPT-6.2 Sol | High |
| M8 — Web Editor | Modular editor, GitHub catalog, package uploads | GPT-6.2 Sol | High |
| M9 — BLE & MIDI | BLE-only stack, controls, editor, MIDI routing | GPT-6.2 Astra | High |
| M10 — Test Effects | Klon, Chorus, Digital Delay, MIDI Tracker | GPT-6.2 Sol | High |
| M11 — NAM & IR | A2-Lite, cabinet IR, heavy DSP scheduling | GPT-6.2 Astra | Extra High |
| M12 — Stabilization | Stress tests, public SDK, release preparation | GPT-6.2 Astra | Extra High |

M0 and M1 may be executed together as the first development task, using GPT-6.2 Astra / High.

## Milestone exit criteria

**M0:** New independent repository exists; source provenance and applicable licenses are documented; build and tests are reproducible.

**M1:** Minimal firmware builds and provides RAW THRU at 44.1 kHz/DMA64; Master and Clip behavior pass automated tests; hardware validation requirements are documented.

**M2:** Each supported sample rate and DMA size has reproducible hardware evidence; unsafe configurations are not exposed as supported.

**M3:** Gate and tuner operate independently of optional effects; USB Audio 44.1/48 integration is tested without contaminating the normal analog signal path.

**M4:** Multiple audio sources and parallel graph branches can be processed correctly, including two instances of one module and an independent Raw DI analyzer.

**M5:** An independently built LLFX executable can be validated, loaded and run without rebuilding firmware.

**M6:** LLFX modules can be installed/removed safely; interrupted installations preserve valid firmware and previously installed modules.

**M7:** LLP presets round-trip reliably, preserving unavailable modules and their parameters.

**M8:** A user can install a module from local storage or a trusted GitHub catalog through the web editor.

**M9:** USB Audio and BLE-MIDI operation coexist without unacceptable audio interruptions or overload.

**M10:** Four test modules exercise serial/parallel audio, shared code, separate instance states, delay memory and MIDI output.

**M11:** NAM and IR run as independently installable modules; their inactive states do not consume Core DSP memory.

**M12:** The system passes release stress/regression tests, has documented limitations and a usable third-party SDK.
