// SPDX-License-Identifier: GPL-3.0-only
import { sha256hex, verifyPackage } from "./pxpkg.js";

// All images report BlackBox_970. Identify the selected build by its pinned manifest.
const manifests = new Map([
  ["0.1.0", "8d2eb423e5e6026bfda63f5c0872cfd106b86ec5082d8639af42b4fd1583556b"],
  ["0.2.0", "c1482e44391886fac572d18718392d404690af31b214f76b925d5bb7b47e3c9a"],
  ["0.2.1", "db53c5c760bc34099979be3948eb23eaf2bfc58a6d118fc2772ef1daec54f4ac"],
  ["0.2.2", "962bcbf8383a3e5f46b58fd56e065d1e80a46bb733b541cbbac0aee71646bbed"],
  ["m3-gate-01", "e9677840fc6997ce83d9b0d0fa3e4edc1cf28f8c1d9dfc429e1c04de341fcc10"],
  ["bench-perf-48000-64", "d16597879891a3efdb9773080879b0b2114ba9ce49a4e122cf54d07d8ba11a00"],
]);

export function latestPublicVersion(versions = manifests.keys()) {
  return Array.from(versions)
    .filter(version => /^\d+\.\d+\.\d+$/.test(version))
    .sort((a, b) => b.localeCompare(a, "en", { numeric: true }))[0];
}

async function getBytes(url) {
  const response = await fetch(url, { cache: "no-store" });
  if (!response.ok) throw new Error("Could not load " + url + " — HTTP " + response.status);
  return new Uint8Array(await response.arrayBuffer());
}

export async function loadBuild(version) {
  const digest = manifests.get(version);
  if (!digest) throw new Error("Unknown COMPUTE build");
  const dir = "./firmware/" + version + "/";
  const manifest = await getBytes(dir + "manifest.json");
  if (await sha256hex(manifest) !== digest) throw new Error("Manifest SHA-256 mismatch");
  const { packages: [entry], label } = JSON.parse(new TextDecoder().decode(manifest));
  const pkg = await verifyPackage(await getBytes(dir + entry.file), entry);
  return { ...pkg, label, sha256: entry.sha256 };
}
