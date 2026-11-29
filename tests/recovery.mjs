// SPDX-License-Identifier: GPL-3.0-only
// Offline integration check with the COMPUTE host and NOR model.
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { mkdtempSync, readFileSync, writeFileSync, rmSync } from "node:fs";
import { join, resolve } from "node:path";
import { tmpdir } from "node:os";
import { createHash } from "node:crypto";

import {main} from "../tools/flash.mjs";
import {logicalImage, ufwEntries} from "../web/pxpkg.js";

// An optional archived reference checkout retains the historical LL 964 comparison.
const workingBaseline = process.argv[2] === "--working-baseline";
const reference = workingBaseline ? resolve("web/firmware/0.2.2") : process.argv[2]
    ? resolve(process.argv[2], "docs/firmware/low-latency")
    : resolve("web/firmware/0.1.0");
const [rollback] = JSON.parse(readFileSync(join(reference, "manifest.json"))).packages;
assert.equal(createHash("sha256").update(readFileSync(join(reference, rollback.file))).digest("hex"),
    workingBaseline ? "8f5c1504bef7712d5514a37bcb70467083f70e64783e8f9bb08473d94f98e784" :
    process.argv[2] ? "48ba23679abeb5127e5f56aa035c173a75e54d5ffb749a0582ef5c6434d9f7bc"
                    : "b422740cc092ecd6314977663f52ac5b3a2b2eeb872eb8337643f465d68ef2b1");
const tmp = mkdtempSync(join(tmpdir(), "compute-nor-"));
try {
    process.env.DEVSIM = join(tmp, "devsim");
    execFileSync(process.env.CC || "cc", ["-O2", "tests/devsim.c", "-o", process.env.DEVSIM], {stdio:"inherit"});
    const {simAccess} = await import("./simpedal.mjs");
    const original = Buffer.alloc(0x100000, 0xff);
    function flashBytes(dir, file) {
        const img = logicalImage(readFileSync(join(dir, file)));
        const e = ufwEntries(img).find(e => e.name === "flash.bin" && e.crcOk);
        return img.slice(e.off, e.off + e.len);
    }
    const ll = flashBytes(reference, rollback.file);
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
        [reference, rollback.file, rollback.product],
    ]) {
        const output = join(tmp, file + ".nor");
        const sim = simAccess([input, "--dump", output]);
        try {
            await sim.ready;
            const dry = [];
            assert.equal(await main(["--dry-run"], {access:sim.access, timing, say:line => dry.push(line)}), 0);
            assert(dry.some(line => line.includes("package COMPUTE-0.2.2-m5-kentaur-01-BlackBox.fwsc")));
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
    console.log("PASS: simulated install and rollback, identities, byte-exact app, SPL and user regions");
} finally { rmSync(tmp, {recursive:true, force:true}); }
