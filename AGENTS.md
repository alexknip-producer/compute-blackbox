## Firmware releases

Commit firmware releases to `main`. Include each installable package and manifest in `web/firmware/<build>/`, add the newest public entry and manifest digest first in `web/catalog.js`, and update the installer module URLs. Run `node tests/installer.mjs`, publish the updated installer and package at the root of `gh-pages`, and verify the default package on the live site in the same release.
