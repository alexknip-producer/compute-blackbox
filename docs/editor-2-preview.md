# Editor 2 preview notes

## Continuous controls

On incremental-capable firmware, range inputs use the revision-checked edit queue. Bluetooth uses quick edits; USB uses the standard edit command and reads the new state after each acknowledgement, because firmware rejects quick edits over USB. One request is in flight; a pending value for the same slot and parameter is replaced by the latest. USB starts with a 33 ms minimum interval and Bluetooth with 70 ms; the interval grows with observed acknowledgement latency (Bluetooth uses twice the smoothed round trip). The final change is queued and must be acknowledged. Polling is suspended during a gesture, and responses cannot overwrite the active range control. Firmware without incremental support keeps its existing change-on-release behavior. Errors and stale revisions stop pending edits and trigger a resync; no parameter gesture writes flash.

The browser test uses a simulated Bluetooth transport, not a pedal. In one run 41 input events over approximately 328 ms produced five transmissions before release and the final value was acknowledged; a separate simulated bypass round trip was approximately 30 ms. The precise values depend on host scheduling. These are not measurements of audible latency, USB throughput, CPU1 or DMA stability.

## Metadata extension

The existing generator already consumes ordered metadata fields and sections, including collapsible sections and sequencer-specific widgets. Section open state is now retained by slot, module identity and section during the page session. A future host-side metadata adapter can supply primary and advanced sections through that layout before rendering; absent group metadata, existing fields remain in their normal order. No current parameters have been assigned to new groups, and no ABI or module descriptor format has been changed. A future standard must define the metadata and its persistence separately.

## Connection boundary

Sound, Library and Copilot share the editor page and its device session. Installer and Editor remain separate pages, each with its own MIDI session; they coordinate access using the existing `compute-pedal-midi` Web Lock. Reusing the live connection across navigation would require a shared application shell or other session owner and a careful firmware-update handoff. This preview does not attempt that refactor or automatic reconnection after flashing.

## Required hardware checks before release

- USB and supported Android Chrome/OTG: connect, browse the repository, install and update LLFX, add to a chain and verify available memory.
- Listen while moving multiple parameters rapidly; measure latency and command rates, including at the smallest supported DMA sizes. Watch CPU1 and DMA diagnostics, audio continuity and physical-control response.
- Switch presets, scenes and effects, use physical controls, and disconnect/reconnect during and immediately after a gesture. Confirm final values and absence of stale writes.
- Check touch dragging, long and parallel chains, complex sequencers, Micro Presets, NAM, IR and TONE3000 with actual modules.
- Exercise diagnostics and full report copying, firmware update and reconnection, Copilot, and recovery on supported firmware. Verify Bluetooth restrictions; do not assume BLE module installation.
