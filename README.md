# MINI EntryNav 1 CarPlay research

**Paused prototype • No working CarPlay projection • No installation package**

Can a 2017 MINI F55 with first-generation EntryNav, a 6.5-inch display and a rotary controller run wired CarPlay on its original hardware? This repository contains the portable experiments from Plan A. The target hardware reference was `000019F7 004.003.003`. Results do not establish support on other units.

A real iPhone accepted the lab identification profile over CarKit and requested an authentication certificate. **The test stopped there.** No certificate was sent. The receiver has never projected an iPhone screen on this MINI.

[Results](docs/RESULTS.md) · [Roadmap](ROADMAP.md) · [Safety](SAFETY.md) · [Contributing](CONTRIBUTING.md) · [Credits](NOTICE.md)

## Run the offline suite

On Linux or Ubuntu under WSL, use Bash, a C11 compiler, Python 3, pkg-config and libusb development headers. On Ubuntu the packages are `build-essential python3 pkg-config libusb-1.0-0-dev`. From the repository root run

```sh
bash test.sh
```

No phone, vehicle, network or root access is required for the tests. Some output is in Dutch. Look for `Offline checks passed`. An optional Node.js check exercises the album-art measurement calculations.

```sh
node EntryNav-CarPlay/plan-a/MINIProef2/test-meting.cjs
```

## Where to start

All paths below are relative to [EntryNav-CarPlay](EntryNav-CarPlay).

| Question | Files |
| --- | --- |
| How are USB network candidates selected? | `linux/cp_usb.c`, `plan-a/test-iphone-profile.py`, `plan-a/test-usb.c` |
| What happens when the phone requests a certificate? | `plan-a/mini-identify.h`, `plan-a/iap2-auth.h`, `plan-a/test-identify.c` |
| How do disconnects and late responses affect the receiver? | `plan-a/carplay-receiver.h`, `plan-a/test-wired.c`, `plan-a/test-iap2.c` |
| What media handling exists? | `plan-a/nbt-rtsp.h`, `plan-a/test-rtsp-stream.c`, `plan-a/entrynav.c` |
| What can the stock audio interface display? | [MINIProef2](EntryNav-CarPlay/plan-a/MINIProef2) for Xcode |

## Optional experiments

Read [SAFETY.md](SAFETY.md) first. In `EntryNav-CarPlay/plan-a` on macOS, run `python3 -IB Mac-test.py`. Choose **4** for offline checks with Xcode command line tools. **1** observes USB, **2** runs the CarKit probe and **3** combines them. CarKit needs pkg-config and libimobiledevice, one unlocked USB iPhone and explicit confirmation. Pairing can persist. Keep result files private.

Open `MINIProef2.xcodeproj` inside the MINIProef2 folder directly in Xcode. Use your own signing team and unique bundle ID. This app plays generated test audio and updates artwork using a synthetic route. The Dutch instructions describe how to compare the phone and radio counters.

The optional `usb-arm.sh` harness uses an isolated QEMU ARM guest. It expects an absolute `MINI_ARM_LAB` path containing a hard-float GCC 15 cross-toolchain and sysroot under `root/`, a Debian ARM kernel named `vmlinuz`, its identical copy under `db/files/boot/` and matching compressed modules under `db/files/usr/lib/modules/`. See `usb-arm.py` for the layout. QEMU must be installed locally. This environment is separate from the offline suite.

## Scope and license

This public selection omits firmware, vendor libraries, vehicle backups, raw captures, private logs, pairing material and full emulator images. The original factory interface experiments cannot be reproduced from this checkout alone.

GPL-3.0-only. See [LICENSE](LICENSE) and [upstream notices](NOTICE.md). Independent research, unaffiliated with Apple, BMW, MINI or Magneti Marelli.
