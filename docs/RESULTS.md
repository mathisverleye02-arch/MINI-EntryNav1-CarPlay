# What the experiments established

These are historical observations from the original project. The public test suite exercises selected software paths with fixtures. It cannot repeat physical measurements.

## Real hardware

- **Stock MINI and iPhone over USB.** Audio, metadata, cover art and rotary control worked. In the moving artwork experiment the radio stayed on frame 004 as the phone advanced from 024 to 040. Another observation held at 012 while the phone advanced from 123 to 200. This route did not deliver usable moving maps.
- **Mac and iPhone.** A trusted Lockdown session opened CarKit with SSL. The iAP2 link negotiated control channel 10 and a maximum of 4096 bytes. The phone sent `1D00`, the lab replied with `1D01`, the phone accepted with `1D02` and requested a certificate with `AA00` about 1 ms later. No physical MFi provider was connected. No certificate, authentication success or projection followed.
- **USB networking.** A separate measurement saw traffic in both directions. The 14 ms CarKit measurement window showed no counter change. Simultaneous traffic remains unconfirmed. Descriptor replay finds candidate NCM interfaces in configurations 5 and 6. Enumeration alone cannot establish which one carries a live session.
- **Head unit.** An enabled Apple authentication setting and successful music playback do not identify the chip version, its capabilities or an authorized interface to it. Running the receiver on the physical head unit remains unverified.

## Lab only

- A short simulated 800 × 480 video run displayed 900 of 900 frames in 30 seconds. A separate 30-minute recovery run displayed 52,006 of 54,000 frames, averaging 28.89 fps with 1,994 skipped frames and a 60.9-second gap. Sustained 30 fps remains unproven. Neither run measured real CarPlay.
- The ARM harness used synthetic authentication responses to exercise message handling, including a simulated `AA05` and a wired start message (`4301`). The RTSP lab answered OPTIONS and deliberately declined protected setup. There is no complete AirPlay receiver.
- The offline tests exercise fragmented input, malformed messages, bounded buffering, timeouts, reconnection and late callback handling. Simulated authentication never establishes Apple approval.

For a new measurement, record the test revision, platform, duration, observed frame count, drops and longest gap. Separate decoder throughput from frames actually presented.
