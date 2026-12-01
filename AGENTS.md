## Firmware releases

Commit firmware releases to `main`. Include each installable package and manifest in `web/firmware/<build>/`, add the newest public entry and manifest digest first in `web/catalog.js`, and update the installer module URLs. Run `node tests/installer.mjs`, publish the updated installer and package at the root of `gh-pages`, and verify the default package on the live site in the same release.

## COMPUTE and LLFX boundaries

- Keep the engine, pedal UI, web editor and storage format independent of individual effects. Put effect behavior and presentation in the module. Extend the host when it removes a shared limitation or exposes a reusable capability. Explain that benefit in an engine change.
- Declare control order, visibility, resource requests and migration data in LLFX metadata. Keep Module IDs and stable parameter coordinates unchanged. Keep historical binary adapters limited to already published formats.
- Treat implementation version, ABI, parameter layout and Flash generation as separate values. Check ABI, bounds and checksums strictly. Default to preserving existing presets, scenes, assignments and unknown snapshot data during updates and downgrades.
- For module-only changes, build and publish only the affected LLFX and its catalog entry. Build and release firmware when the engine, pedal UI or device protocol changes.
