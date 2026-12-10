# M9 DMA budget measurements

m9-budget-01 retains the BLE profile and adds parameter-dependent accounting for
synchronous LLFX. QUADRAMASCHINE V7 enables factory Voice B at +12 ST and
−6 dB, centered with zero delay. Voice A remains at +7 ST and −3 dB.

## Findings

The reported physical failure in Minimal mode has not been reproduced.
On m9-ble-03, both the factory configuration and four upward POLY voices
accepted COMPUTRESSOR twice after removal. Each command was acknowledged.
Consequently these results do not establish the trigger of that unit's
NO DMA BUDGET message.

The planner returns that message when every compatible candidate fails its
budget or retained overload evidence. It already enumerates DMA8 through
DMA128. USB audio pins the DMA epoch and has its own refusal message.

The following systemic limitations were confirmed.

- Admission profiles a private instance with three short calls at initial
  and extreme controls. It retains those costs for the instance's lifetime.
  QUADRAMASCHINE declares state RAM and transport latency, with CPU cost
  measured by the host. There is no stored global-loop CPU declaration.
- Graph history formerly identified the binaries, enabled slots, topology,
  clock and services. Changes to parameters or tempo reused old overload
  flags and peaks.
- Minimal reacted to overload and topology changes. It had no periodic
  foreground path for returning to a smaller DMA after load decreased.

The register-model regression reproduces a refusal at every DMA with an
inflated cold-call reserve, then accepts the same graph with measured
current-setting peaks. It also checks parameter invalidation and automatic
DMA64 to DMA8. This is a controlled planner regression, not reproduction of
the reported hardware event.

After integrating the current M9 source, a four-voice test also exposed
two DMA faults during a module activation while graph planning held global
interrupts disabled. Planning now runs in preemptible foreground code.
The publication transaction rechecks the service mask before replacing the
route.

## Accounting

The audio callback measures each synchronous LLFX call in TIMER4 ticks,
24 ticks per microsecond. At 396 MHz it normalizes measurements to the
360 MHz reference used by the planner. After 48,000 rendered frames, a
current-setting observation can replace the admission probe. The allowance
is the larger of two recent peak windows, plus 25% and 2 microseconds per
invocation. A change to user controls or tempo starts a new measurement
epoch. Changes in block size conservatively scale the retained peak across
the muted DMA transition.

Graph history includes the parameter/tempo fingerprint. Every two seconds,
Minimal considers a smaller compatible size using the normal admission and
muted startup checks. Existing runtime pressure observation handles rising
load. Active USB streams keep their admitted DMA size.

Asynchronous wet, split and NAM processing retain their separate CPU1 paths.
Synchronous QUADRAMASCHINE runs on CPU0. Bypassed slots contribute no active
cost. Explicitly retained synchronous tails contribute their existing tail
reserve. Each graph slot is charged once. Removing an instance removes its
cost. Current measurements naturally include active voice count, UNISON,
DETUNE, filtering, delay rates and feedback within the LLFX entry point.
Individual voice costs are not separately exported by the module.

## Before and after

The table isolates the budget changes on the m9-ble-03 source baseline.
The published build also incorporates subsequent m9-ble-08 and m9-voice-02
changes from main.

Strict COMPUMULATOR at 360 MHz and 48 kHz, with the same V7 LLFX binary and
288,000 input frames. Each run removes and re-adds COMPUTRESSOR twice.
The factory case has two MONO voices. The heavy case has four POLY voices
at +7/+12/+19/+24 ST, detune and 95% individual feedback, with mixed delay
rates. Both firmware versions finished at DMA8.

| Measurement | m9-ble-03 | m9-budget-01 |
| --- | ---: | ---: |
| Factory chain mean audio IRQ occupancy | 30.88% | 31.61% |
| Factory chain peak IRQ | 66.22 µs | 65.13 µs |
| QUADRAMASCHINE DMA8 reserve, factory setting | 93.79 µs | 56.17 µs |
| COMPUTRESSOR DMA8 reserve, factory setting | 30.00 µs | 6.58 µs |
| Combined reserve including 45 µs host allowance | 168.79 µs | 107.75 µs |
| Heavy chain mean audio IRQ occupancy | 65.04% | 65.76% |
| Heavy chain peak IRQ | 127.63 µs | 132.05 µs |
| QUADRAMASCHINE DMA8 reserve, heavy setting | 93.83 µs | 149.46 µs |

The heavy setting raises its measured reservation above the old short probe.
Accounting adds about 0.7 percentage points of mean CPU0 IRQ occupancy in
these captures. The firmware adds 696 bytes of linked SRAM and 2,608 bytes
of app Flash. LLFX private state remains 161,452 bytes.

Factory chains passed fixed DMA8/16/32/64/128 and Minimal with no late blocks,
DMA gaps or ownership faults. Six intentionally masked completions at DMA8
occurred while the serializer repeated silent banks during the two library
reads. The host suite checks scene recall, bypass, resource rollback, changed
parameters, budget invalidation and return to smaller DMA. Native delay tests
check transitions across the sample-rate thresholds and feedback at 95%.

The emulated before/after runs cannot identify an intermittent physical
callback delay or radio contention. Verify the reported add-module sequence
on the pedal with m9-budget-01 and record the enabled voices, USB audio state and
any remaining refusal.


On the final combined M9 build, the heavy Minimal run completed 288,000
frames with two COMPUTRESSOR removals/re-additions, zero diagnostics,
zero DMA gaps and zero late blocks. Peak IRQ was 143.84 microseconds
and minimum slack was 22.82 microseconds. The complete host suite,
package validation and installer checks passed.

## M12 live DMA policy (m12-dma-policy-02)

MINIMAL keeps the current DMA on bypass and after spillover ends. Scene changes
and effect activation can raise the size. Live parameter edits continue billing
the full callback against its deadline. Recall and explicit selection of MINIMAL
perform full admission.

Adding, removing, replacing or moving a live slot starts a two-second timer.
Each structural edit restarts it. At expiry the planner uses the current graph,
timings, worker limits and MINIMAL headroom to select a smaller compatible size.
It excludes speculative short-buffer trials. A USB stream, tuner, deadline pressure
or insufficient budget consumes the check. Input and output levels do not enter
the decision. Parameter changes and bypass leave the timer alone. A protective
upshift cancels any outstanding check.

The stock JieLi driver still drains the serializer, reopens the rings and ramps
the amplifier for a physical size change. In COMPUMULATOR a sustained synthetic
overload forced DMA8 to DMA16. The trace contained three missing PCM frames and
640 frames with the amp disabled. The live driver handoff remains an open issue.

The structural regression is reproducible with
`python3 tests/dma_topology_compumulator.py <firmware.fwsc> <empty-output-dir>`.
On the M12 policy-02 image the scheduled DMA16 to DMA8 downshift lost three
PCM frames and held the amp off for 552 frames (11.5 ms at 48 kHz). Separate
DMA8 runs with the three-module granular chain confirmed 55 DENSITY writes
each through USB and a simulated encrypted BLE peer at the ATT boundary.
Both runs retained the driver epoch with zero missed blocks or faults. The
BLE run exercised the device's GATT/editor handler and panel permission dialog.
RF timing and physical output require a pedal.
