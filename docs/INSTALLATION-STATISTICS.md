# Installation statistics

The installer and Editor 2.0 share the **Share anonymous installation statistics** setting on the same origin. It is enabled by default and can be turned off in the installer footer or in the editor's Settings. The choice lives in local storage.

An event is queued only after the pedal acknowledges a persistent LLFX write or the firmware updater verifies that the pedal has rebooted. This includes Resume and each confirmed Basic Modules write. Replacing a module already in the library counts as an update. Downloads, page visits, volatile loads, IRs and user NAM captures generate no events.

Events contain a random UUID, the operation type, the firmware build or LLFX package version as a string, and the stable LLFX ID as an eight-digit hexadecimal string prefixed with `0x`. Firmware events use `null` for the module. Requests omit credentials and referrers. The application adds no device identifiers, IP fields or user content to the payload.

Delivery runs independently of the pedal transaction. The browser sends the JSON body as `text/plain;charset=UTF-8`, so it can issue a CORS POST without an OPTIONS preflight. The Worker reads the body as JSON and returns its normal status and CORS headers. A successful response removes the event. Network failures, timeouts, HTTP 408/425/429 and server errors can trigger up to two retries with the same UUID. The most recent 64 pending events are kept locally for up to seven days and retried on the next visit or when the browser comes back online. Opting out clears pending events. The Worker must deduplicate by UUID, including when a write succeeds and the response is lost.

## Browser diagnostics

The browser console reports terminal failures under `[COMPUTE statistics]`. Inspect the matching POST in DevTools → Network for the browser's underlying error. A successful OPTIONS request does not verify that POST reaches the Worker. Cloud Chromium received HTTP 400 `Invalid event` on both JSON and plain-text POSTs containing `{}`, and HTTP 200 on `/stats`. The requests reached the Worker over HTTP/2 with and without QUIC enabled. The cloud browser required a certificate exception for that probe. This does not isolate a connection reset on a different network or test HTTP/3.

If Chrome still reports `ERR_CONNECTION_CLOSED`, compare a second network and a temporary Chrome session with QUIC disabled. If the failure follows the `workers.dev` hostname, use a custom domain on the same Worker:

1. In Cloudflare, open **Workers & Pages → compute-telemetry → Settings → Domains & Routes → Add → Custom Domain**. Choose a hostname in an active Cloudflare zone you control. Keep the existing Worker and its `DB` binding.
2. Keep the Pages origin `https://alexknip-volgastimme.github.io` in the Worker's CORS responses, including POST error responses. From Pages, POST `{}` as `text/plain` to the new host's `/event` and expect HTTP 400. Check that `/stats` returns the same data. The invalid POST performs no write.
3. Add the verified custom HTTPS `/event` URL first in the `endpoints` list in `web/telemetry.js`. Keep the original URL as a fallback and publish the module with a new cache version. Both endpoints must use the same event table with a unique ID.

## Tests

Run `node tests/telemetry.mjs`, `node tests/installer.mjs`, `node tests/storage.mjs` (with the NOR model built), `python tests/telemetry_browser.py` and `python tests/wireless_library_browser.py`. Test events are intercepted locally. Chromium covers a simulated closed connection, firmware install and Resume, recovery after reload and LLFX installs and updates through the BLE editor.
