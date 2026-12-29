#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/EntryNav-CarPlay/plan-a"
bash test.sh
bash test-usb.sh
bash test-carplay.sh
python3 -IB test-iphone-profile.py
python3 -IB test-mini-mac-usb.py
python3 -IB test-mac-car.py
work=$(mktemp -d)
trap 'rm -f -- "$work/map"; rmdir -- "$work"' EXIT
cc -std=c11 -O2 -Wall -Wextra -Werror test-map-state.c -o "$work/map"
"$work/map"
echo 'Offline checks passed. No device or projection tested.'
