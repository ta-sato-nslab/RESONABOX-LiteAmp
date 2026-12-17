# LiteAmp Controller (Creator Lab Mobile & Web)

This directory contains the Creator Lab embedded controller (`clcontrol`) for **LiteAmp** (`org.nslab.liteamp-box` `v0.9.3`).

- `mobile/` — Touch interface used inside the LIVTRA Creator Lab mobile companion app over Bluetooth MIDI (`shared/creator.js`).
- `web/` — Desktop browser interface using Web MIDI (`?demo=1` runs an in-memory simulator).
- `shared/` — Real-time LiteAmp SysEx (`F0 7D 4C 41`) & MIDI CC protocol layer (`protocol.js`, `state.js`, `device.js`, `ui-helpers.js`), plus ResonaBridge identity verification (`identity.js`) and native mobile host bridge (`creator.js`).

> Note: `device/companion.h` is a starter template reference left unused because `src/app.cpp` directly implements the full LiteAmp MIDI CC + SysEx protocol on USB and Bluetooth MIDI.
