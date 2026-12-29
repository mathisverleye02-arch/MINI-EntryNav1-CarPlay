#!/bin/bash
set -euo pipefail
src=$(cd "$(dirname "$0")" && pwd)
flags=()
sources=("$src/usb-arm.c")
if [[ ${1:-} == start-test ]]; then
    flags=(-DARM_START_TEST)
    sources=("$src/test-iap2.c" "$src/entrynav.c")
fi
if [[ ${1:-} == nbt ]]; then flags=(-DMINI_NBT); fi
cd -- "${MINI_ARM_LAB:?Set MINI_ARM_LAB to an absolute path to the ARM lab}"
export PATH="$PWD/root/usr/bin:$PATH" LD_LIBRARY_PATH="$PWD/root/usr/lib/x86_64-linux-gnu"
work=$(mktemp -d "$PWD/usb-arm.XXXXXX")
echo "$work"
arm-linux-gnueabihf-gcc-15 "${flags[@]}" --sysroot="$PWD/root" -march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=hard -static -O2 -Wall -Wextra -Werror "${sources[@]}" -o "$work/init"
python3 -IB "$src/usb-arm.py" "$work/init" "$work/initrd"
limit=50
extra=
if [[ ${1:-} == dial ]]; then limit=0; extra=MINI_DIAL=1; fi
timeout --foreground -k 2 "$limit" qemu-system-arm -machine virt,highmem=off -cpu cortex-a15 -accel tcg \
    -sandbox on,obsolete=deny,elevateprivileges=deny,spawn=deny,resourcecontrol=deny \
    -m 384M -nodefaults -nic none -display none -monitor none -serial stdio \
    -audio none -no-reboot -kernel vmlinuz -initrd "$work/initrd" \
    -append "console=ttyAMA0 rdinit=/init loglevel=4 panic=1 $extra" | tee "$work/output"
if [[ ${1:-} == start-test ]]; then
    grep -q '^START_ARM_PASS' "$work/output"
elif [[ ${1:-} == nbt ]]; then
    [[ $(grep -c '^NBT_HOST 4301=1 endpoint=decoded simulated_auth=1 projection=0' "$work/output") == 2 ]]
    grep -q '^NBT_ARM_PASS' "$work/output"
else
    grep -q '^USB_ARM_PASS' "$work/output"
fi
