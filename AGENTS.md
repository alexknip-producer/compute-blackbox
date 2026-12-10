## Firmware releases

Use the M9 Bluetooth MIDI profile (`make m9-ble`) for ongoing firmware development. The baseline is `m9-budget-01` on `main`.

Commit and push firmware changes directly to `main`. Give every installable build its own immutable ID, including intermediate diagnostics and experiments. Publish it immediately in the public installer as part of the same change.

Put the package and manifest in `web/firmware/<build>/`, add a visible entry and the manifest SHA-256 at the top of `web/catalog.js`, and update the installer module URLs. Label diagnostic and experimental versions explicitly. Keep previous versions available for rollback and automatically select the newest non-link-only build by default; preserve explicit version links and manual selection.

Run `node tests/installer.mjs`, publish the changed web files and package at the root of `gh-pages`, and wait for GitHub Pages to serve the new version. Fetch the live version-specific page, catalog, manifest and package. Verify the manifest digest against the catalog and the package size and SHA-256 against the manifest. Include the direct `?version=<build>` installation link and verified package checksum in the release report.

## COMPUTE and LLFX boundaries

- Keep the engine, pedal UI, web editor and storage format independent of individual effects. Put effect behavior and presentation in the module. Extend the host when it removes a shared limitation or exposes a reusable capability. Explain that benefit in an engine change.
- Declare control order, visibility, resource requests and migration data in LLFX metadata. Keep Module IDs and stable parameter coordinates unchanged. Keep historical binary adapters limited to already published formats.
- Treat implementation version, ABI, parameter layout and Flash generation as separate values. Check ABI, bounds and checksums strictly. Default to preserving existing presets, scenes, assignments and unknown snapshot data during updates and downgrades.
- For module-only changes, build and publish only the affected LLFX and its catalog entry. Build and release firmware when the engine, pedal UI or device protocol changes.
