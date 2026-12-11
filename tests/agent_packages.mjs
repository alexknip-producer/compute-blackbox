// Verify each distributed manifest and package with the installer's own parser.
import {readFile, readdir} from "node:fs/promises";
import {installerChoices, loadBuild} from "../web/catalog.js";

const web = new URL("../web/", import.meta.url);
globalThis.fetch = async path => new Response(await readFile(new URL(path, web)));
const versions = new Set(installerChoices().map(row => row.version));
for (const dir of await readdir(new URL("firmware/", web), {withFileTypes:true})) {
  if (dir.isDirectory()) versions.add(dir.name);
}
for (const version of versions) await loadBuild(version);
console.log("PASS catalog, manifests and package digests for", versions.size, "firmware builds");
