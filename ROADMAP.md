# Roadmap

The project is paused. Contributions can proceed independently on the following questions.

1. **USB concurrency.** Extend the counter tests to cover longer sessions and interface changes. Require traffic in both directions on the same verified phone interface during the CarKit interval. Report ambiguous observations as inconclusive.
2. **Authentication.** Identify an authorized provider and supported API. Keep the receiver closed on absence, rejection, timeout or disconnect. A real device must confirm success before any claim of authentication.
3. **Media receiver.** Add offline tests for stream negotiation, buffering, synchronized audio and video, microphone routing and controller events. Keep simulated state separate from live sessions.
4. **Long runs.** Reproduce the long display gap using synthetic media. Log queue depth, render timestamps and recovery time over at least 30 minutes.
5. **Head unit feasibility.** Establish a documented, authorized way to run software on EntryNav 1. No deployment route has been demonstrated. Stop at lab validation if none is available.

A working result requires an authorized session, visible projection, audio, input and clean reconnect on real hardware. A passing fixture is only evidence for the code it exercises.
