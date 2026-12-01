# NAM Legacy

This archive contains the original single-core LLFX, its reference capture, converter and kernel sources. Existing presets keep the original factory ID and bank IDs. To reproduce the archived image from the repository root with the JieLi toolchain run the following commands.

```sh
python3 sdk/llfx/build.py archive/nam-legacy/module.json archive/nam-legacy/nam.c build/modules/nam-legacy.bin
node archive/nam-legacy/build.mjs build/modules/nam-legacy.bin build/modules/NAM-Legacy.llfx
cmp archive/nam-legacy/NAM.llfx build/modules/NAM-Legacy.llfx
```
