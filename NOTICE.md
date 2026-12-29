# Attribution and modifications

This public selection and its original contributions use GNU GPL version 3 only. See [LICENSE](LICENSE). No warranty is provided.

Copyright (C) 2026 Valentin Radu

- [valinet/nbt-aacp](https://github.com/valinet/nbt-aacp/tree/main/src/carplay) supplied the unchanged files `cp.h`, `cp_input.c` and `cp_annexb.h` under `EntryNav-CarPlay/plan-a/upstream`. Their Git blob IDs and the additional permission under GPL section 7 are preserved in [BRONNEN.md](EntryNav-CarPlay/plan-a/BRONNEN.md). See the [original GPL notice](https://github.com/valinet/nbt-aacp/blob/main/NOTICE.md#gplv3-parts).
- The Linux USB implementation adapts the interface layout and NTB negotiation from the above project's `src/carplay/cp_usb.c` for libusb.
- The wired link, start and RTSP adaptations in `iap2-link.h`, `nbt-start.h` and `nbt-rtsp.h` draw on `cp_iap2.c` and `cp_airplay.c` from [JayJay3071/nbt-android-auto](https://github.com/JayJay3071/nbt-android-auto/tree/084faf411e867854510af1c3a069171594f2019a/src/carplay). They isolate wired lab paths, bound messages and guard session state.

The modified files were prepared for this research release on 2026-12-29. The BMW NBT additional permission applies as stated in the original notice. No rights to proprietary libraries, trademarks or Apple authentication material are granted here.
