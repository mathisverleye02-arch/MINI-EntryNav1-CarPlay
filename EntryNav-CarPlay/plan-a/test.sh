#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
set -eu
cd -- "$(dirname -- "$0")"
work=$(mktemp -d)
trap 'rm -f -- "$work/usb.o" "$work/test"; rmdir -- "$work"' EXIT
echo "Plan A | offline op $(uname -m), geen verbinding met de auto"
cc -std=c11 -O2 -Wall -Wextra -pthread test.c entrynav.c -o "$work/test"
"$work/test"
pkg-config --exists libusb-1.0 || { echo "libusb-1.0 ontbreekt."; exit 1; }
cc -std=c11 -O2 -Wall -Wextra -pthread -Iupstream $(pkg-config --cflags libusb-1.0) -c ../linux/cp_usb.c -o "$work/usb.o"
echo "OK  Linux USB-code gecompileerd met de originele cp.h."
echo "Proef klaar. Geen CarPlay-sessie, installatie of hardwaretest."
