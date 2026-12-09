# Installation statistics

The installer and Editor 2.0 share the **Share anonymous installation statistics** setting on the same origin. It is enabled by default and can be turned off in the installer footer or in the editor's Settings. The choice lives in local storage.

An event is queued only after the pedal acknowledges a persistent LLFX write or the firmware updater verifies that the pedal has rebooted. This includes Resume and each confirmed Basic Modules write. Replacing a module already in the library counts as an update. Downloads, page visits, volatile loads, IRs and user NAM captures generate no events.

Events contain a random UUID, the operation type, the firmware build or LLFX package version as a string, and the stable LLFX ID as an eight-digit hexadecimal string prefixed with `0x`. Firmware events use `null` for the module. Requests omit credentials and referrers. The application adds no device identifiers, IP fields or user content to the payload.

Delivery runs independently of the pedal transaction. Network failures, timeouts, HTTP 429 and server errors can trigger up to two retries with the same UUID. Pending retries are kept in the current page and respect the shared preference.

Run `node tests/telemetry.mjs`, `node tests/installer.mjs` and `node tests/storage.mjs` with the NOR model built for the last test. All three substitute local responses for telemetry.
