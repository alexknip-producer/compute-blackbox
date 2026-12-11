---
name: compute-editor
description: Use for the COMPUTE web editor, UI controls, preset recall, device synchronization, wired or wireless library and browser regressions.
---

# Editor and protocol

Start from [editor events](../../../docs/EDITOR-EVENTS.md), [wireless library](../../../docs/WIRELESS-LIBRARY.md) or [LLP storage](../../../docs/LLP.md) for the interface being changed. Trace the actual browser entry point to its model. Keep the editor independent of individual effects and preserve unknown preset data, revisions and stable coordinates.

Run the selector on the real diff. Editor tests cover catalog checks, stale writes, reconnects and restore paths. Browser tests use simulated USB/BLE devices with Chromium. For a device-facing regression, test the gesture and device response including timeout, concurrent revisions and reconnect. For storage changes run the firmware register model too. Report which evidence came from Chromium, host firmware, or a physical connection.
