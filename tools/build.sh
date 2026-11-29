#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tc=${JIELI_TOOLCHAIN:-$HOME/.jieli/toolchain}
cc=$tc/pi32v2/bin/clang
ld=$tc/pi32v2/bin/ld
oc=$tc/common/bin/objcopy
od=$tc/common/bin/objdump
b=build
bsp=firmware/hardware/bsp
sdk=firmware/hardware/sdk
mkdir -p "$b"
python3 tools/gains.py > "$b/gains.inc"
compile() {
    "$cc" -target pi32v2 -mcpu=r3 -mfprev1 -Os -ffunction-sections -fdata-sections \
        -fno-builtin -Wall -Werror=implicit-function-declaration -Wno-unused-function \
        -I"$bsp" -Ifirmware/hardware -Ifirmware/audio -Ifirmware/usb -I"$b" "$@"
}
for file in crt0 fm1_vec fm1_isr; do
    compile -c "$bsp/$file.S" -o "$b/$file.o"
done
compile -c firmware/core/compute.c -o "$b/core.o"
compile -c firmware/audio/raw.c -o "$b/raw.o"
"$cc" -target pi32v2 -Os -c -x ir "$sdk/iis.bc" -o "$b/iis.o"
"$ld" --gc-sections -e _start -T firmware/app.ld -Map "$b/compute.map" \
    "$b/crt0.o" "$b/fm1_vec.o" "$b/fm1_isr.o" "$b/core.o" "$b/raw.o" "$b/iis.o" -o "$b/compute.elf"
for section in text ram_text data; do
    "$oc" -O binary -j ".$section" "$b/compute.elf" "$b/$section.bin"
done
cat "$b/text.bin" "$b/ram_text.bin" "$b/data.bin" > "$b/COMPUTE-0.1.0.bin"
# Match the reference loader compilation independently of the app's CPU/FPU flags.
"$cc" -target pi32v2 -c firmware/loader/crt0_ldr.S -o "$b/loader-start.o"
"$cc" -target pi32v2 -Os -ffunction-sections -fno-builtin -Wall -Wno-unused-function \
    -I"$bsp" -c firmware/loader/loader.c -o "$b/loader.o"
"$ld" --gc-sections -e _start -T firmware/loader/loader.ld "$b/loader-start.o" "$b/loader.o" -o "$b/loader.elf"
"$oc" -O binary -j .text "$b/loader.elf" "$b/loader.bin"
"$od" -h "$b/compute.elf" > "$b/app-sections.txt"
"$od" -h "$b/loader.elf" > "$b/loader-sections.txt"
python3 tools/check_layout.py "$b"
python3 tools/mkloader.py "$b/loader.bin" "$b/ota.bin"
python3 tools/pxpkg.py "$b/COMPUTE-0.1.0.bin" "$b/ota.bin" "$b" --version 70 --label 'COMPUTE 0.1.0' --sdk-files "$sdk/packager"
