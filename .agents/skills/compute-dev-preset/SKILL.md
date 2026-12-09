---
name: compute-dev-preset
description: Generate or revise a COMPUTE Black Box dev preset from a short spoken or written request, then replace the one GitHub JSON file. Use for requests such as "сделай пресет для compute", "dev preset", or changes to the current dev preset.
---

# COMPUTE dev preset (alpha)

Execute the request; do not merely describe settings or send a task for Codex. Use the GitHub connector, repository `alexknip-volgastimme/compute-blackbox`, branch `dev-preset`, file `dev-preset.json`. Read the existing file to obtain its current blob SHA. Replace this file using the GitHub update-file action; never touch main, gh-pages, firmware, releases, the user bank, or any other file. No CI, no LLP binary generation, no ZIP, no separate files per preset. One commit per changed preset. Do not claim success if the write fails.

## Fast path

1. Read `web/modules/catalog.json` on main for exact module ID and published version; fetch only the relevant source manifests for controls that the request changes. Parallelize independent reads. A module requested with defaults needs only ID and version. For a revision, start from the current dev-preset.json and keep unspecified settings; for a new preset, start fresh.
2. Resolve requested effect parameters from the current manifest's parameters array in declaration order (not LCD order or metadata.order). Sources: `modules/pedal-effects/<name>.json` or `modules/pedal-effects/<name>/module.json`, `modules/ettorebox/<name>.json`, `modules/pedal-effects/eq/`, `modules/kentaur/module.json`, `modules/mistress/module.json`, `modules/nam/module.json`, `modules/digital-delay/tempo.json`. Match ID and version; if source differs from published catalog, resolve actual published LLFX descriptors before writing. Never guess indexes or values. Values are native raw integers. For a choices table, raw = min + choice index × step; check exact choices and bounds. Omitted values use binary factory defaults. With a named key/scale, harmony intervals like +3 +5 +7 mean diatonic third/fifth/seventh unless explicitly described as semitones.
3. Write only compact JSON according to the contract below. Commit the replacement to `dev-preset`. Verify returned commit SHA. On conflict, reread the file and apply the requested edit to the current version. Do not ask unnecessary questions. Use musically sensible defaults; if a field cannot be resolved, report that rather than inventing it.

## JSON contract

```json
{
  "format": 1,
  "name": "E MINOR 7",
  "chain": [
    {
      "id": 1129337427,
      "version": 1
    },
    {
      "id": 1364541764,
      "version": 11,
      "values": {
        "1": 1,
        "2": 4,
        "3": 1,
        "6": 51,
        "8": 16,
        "14": 51,
        "16": 18,
        "22": 51,
        "24": 20
      }
    }
  ]
}
```

- format: 1. name: 1–16 printable ASCII characters. chain: ordered array of up to 16 instances, including duplicates. id and version: exact numeric catalog values, not strings. values: object mapping zero-based raw descriptor indices (strings) to native integer values; omit if defaults. scenes: optional ordered subset of "ABCD"; default "ABCD" (enabled in all scenes); "" bypasses everywhere.
- Optional preset fields: scene ("A"–"D", default A), bpm (30–250, default 120), dma ("MINIMAL" or 8/16/32/64/128, default MINIMAL), limit (50–90, default 80), parallel (boolean, default false; maximum 2 effects if true). gate: optional {enabled,threshold,attack,release}; threshold 0=AUTO, 1..25=-84..-12 dBFS in 3 dB steps; attack 0=AUTO,1=1ms,2=4ms,3=12ms,4=30ms; release 0=AUTO,1=40ms,2=100ms,3=250ms,4=600ms. Gate default off.
- Example: COMPUTRESSOR defaults -> QUADRAMASCHINE v11 MONO DIATONIC E MINOR, voices A/B/C +3rd/+5th/+7th at -6 dB, D OFF; all other defaults. Values are version-specific; check them against the current source for new requests.
- Editor compiles and validates LLP4 using the published LLFX binaries and loads into the unsaved working preset. All referenced modules must already be installed in matching versions. USB for alpha.

## Reply

After the confirmed GitHub update reply only: **Готово — NAME.** Optionally include a one-line link to the current dev preset. Do not explain parameters, give downloads or reproduce code unless asked. If unable to publish, give one concise error. Never say the pedal was loaded by ChatGPT; the user presses Dev Preset (alpha) in the editor.
