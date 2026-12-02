# Optimist BLE

The BLE C sources and WL82 HAL come from [w0ts/optimist](https://github.com/w0ts/optimist/tree/0aa4a2116330931edfe1be3dfe4077bbf44bbe97), revision `0aa4a2116330931edfe1be3dfe4077bbf44bbe97`. The source layout corresponds to upstream `firmware/src/ble` and `firmware/hal`. The BLE stack is the work of hdavid and the Optimist contributors. Optimist is copyright 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments, and the Optimist contributors.

The copied source files carry their original SPDX headers. COMPUTE uses the GPL-3.0-only option for dual-licensed files. The GPL text is at the repository root. The captured RF table retains its Apache-2.0 licence and attribution.

The COMPUTE board glue is in `firmware/ble` and `firmware/core/ble_service.h`. COMPUTE modifies the two WL82 HAL headers to stop the RF program on the first BBP, RF-SPI or opcode error. Black Box overrides the FM-1 T34 value, samples the baseband end address and VCO probes at startup, and uses the comparator command nibble from BlackBox_023. See the [M9 hardware investigation](../../docs/M9-BLE.md). The captured input tables are unchanged. During the m9-ble-05 experiment the RF-SPI write path can substitute measured VCO bank fields. Driver hooks validate the baseband DMA descriptors before link start and count advertising and interrupt activity.
