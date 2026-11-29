// SPDX-License-Identifier: GPL-3.0-only
// Integration check with the pinned reference host and its NOR model.
// Run from the COMPUTE root, passing an unmodified reference checkout.
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { mkdtempSync, readFileSync, writeFileSync, rmSync } from "node:fs";
import { join, resolve } from "node:path";
import { tmpdir } from "node:os";
import { pathToFileURL } from "node:url";

const ref = resolve(process.argv[2]);
const sha = execFileSync("git", ["-C", ref, "rev-parse", "HEAD"], {encoding:"utf8"}).trim();
assert.equal(sha, "fc2443d3aec6a6c734499fff5af0f26485000a82");
const fromRef = (file) => import(pathToFileURL(join(ref, file)));
const {main} = await fromRef("tools/flash.mjs");
const {logicalImage, ufwEntries} = await fromRef("docs/pxpkg.js");
const tmp = mkdtempSync(join(tmpdir(), "compute-nor-"));
try {
    const c = readFileSync(join(ref, "tests/devsim.c"), "utf8")
        .replace("../firmware/bsp/chip/ota.c", resolve("firmware/hardware/bsp/ota.c"))
        .replace("../loader/ldr_core.c", resolve("firmware/loader/ldr_core.c"));
    writeFileSync(join(tmp, "sim.c"), c);
    process.env.DEVSIM = join(tmp, "devsim");
    execFileSync(process.env.CC || "cc", ["-O2", join(tmp, "sim.c"), "-o", process.env.DEVSIM]);
    const {simAccess} = await fromRef("tests/simpedal.mjs");
    const reference = join(ref, "docs/firmware/low-latency");
    const original = Buffer.alloc(0x100000, 0xff);
    function flashBytes(dir, file) {
        const img = logicalImage(readFileSync(join(dir, file)));
        const e = ufwEntries(img).find(e => e.name === "flash.bin" && e.crcOk);
        return img.slice(e.off, e.off + e.len);
    }
    const ll = flashBytes(reference, "BlackBox_964.fwsc");
    original.set(ll);
    for (let i = 0xa3000; i < original.length; ++i)
        if (i < 0xe0000 || i >= 0xe5000) original[i] = (i * 7) & 255;
    let input = join(tmp, "initial");
    writeFileSync(input, original);
    const timing = {afterUpgrade:50, afterStep1:50, loaderWait:5000, step1Idle:3000,
        step2Idle:5000, afterWrite:50, backWait:5000, perRequest:0, poll:50};
    const dirM2 = resolve(process.argv[3] || "build");
    const pkgM2 = JSON.parse(readFileSync(join(dirM2, "manifest.json"))).packages[0];
    for (const [dir, file, id] of [
        [dirM2, pkgM2.file, "BlackBox_970"],
        [reference, "BlackBox_964.fwsc", "BlackBox_964"],
    ]) {
        const output = join(tmp, id);
        const sim = simAccess([input, "--dump", output]);
        try {
            await sim.ready;
            const rc = await main(["--confirm-flash", "--manifest", join(dir, "manifest.json"),
                "--package", join(dir, file)], {access:sim.access, timing, say:console.log});
            assert.equal(rc, 0);
            assert(sim.log.includes("app " + id));
        } finally { await sim.end(); }
        const after = readFileSync(output);
        const expected = flashBytes(dir, file);
        assert(after.subarray(0x4000, 0xa3000).equals(expected.subarray(0x4000)));
        for (const [lo, hi] of [[0, 0x4000], [0xa3000, 0xe0000], [0xe5000, 0x100000]])
            assert(after.subarray(lo, hi).equals(original.subarray(lo, hi)));
        input = output;
    }
    console.log("PASS: simulated 964 -> COMPUTE -> 964, identities, byte-exact app, SPL and user regions");
} finally { rmSync(tmp, {recursive:true, force:true}); }
