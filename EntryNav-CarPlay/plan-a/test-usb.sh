#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
set -eu
cd -- "$(dirname -- "$0")"
work=$(mktemp -d)
trap 'rm -f -- "$work/usb-test"; rmdir -- "$work"' EXIT
pkg-config --exists libusb-1.0 || { echo "libusb-1.0 ontbreekt."; exit 1; }
# Use the installed header only. Unsimulated libusb calls must fail at link time.
cc -std=c11 -O2 -Wall -Wextra -pthread -Iupstream $(pkg-config --cflags libusb-1.0) \
    ../linux/cp_usb.c test-usb.c -o "$work/usb-test"
"$work/usb-test"
