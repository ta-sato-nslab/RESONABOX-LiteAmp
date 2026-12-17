# LiteAmp

<!--
  This README is the project's page in Creator Lab. Resona Lab uploads it with every
  release, so write it for players, not developers (developer notes go in DEVELOPING.md).
  Keep it current: when controls or behaviour change, update "How to use it" and "Controls".
  Images: put them in images/ and add a Markdown image link to a relative path such as images/screen.png.
  Comments like this one are not shown on the page.
-->

**LiteAmp** is a dual-channel NAM (Neural Amp Modeler) guitar amplifier simulator Box App for **RESONA BOX**. It bundles custom **LiteAmp Pre** (`1.2.1`) and **LiteAmp Post** (`1.2.1`) Sound Modules, allowing you to switch between two independent channels (`CH A` / `CH B`) like a two-channel amp head, and includes a built-in **Creator Lab Mobile (Bluetooth MIDI) / Web MIDI Controller**, full external MIDI support, and a full-featured **Web Utility** hosted on GitHub Pages (<https://ta-sato-nslab.github.io/RESONABOX-LiteAmp/>).

![LiteAmp](images/hero.png)

## Important Notice (Before Installing)

- **Please back up your RESONA BOX NAM / IR slots before loading custom models**:
  LiteAmp does not use isolated model storage; it directly references shared **NAM slots (default: 24–30)** and **Cab IR slots (default: 28–30)** on your RESONA BOX. Loading or swapping custom NAM captures or Cab IRs for LiteAmp will **overwrite those slots on the device**, so please back up your existing models and presets in Resona Lab before installing or modifying slots.
- **Bundled Modules & Existing Presets**:
  **LiteAmp Pre (`1.2.1`)** and **LiteAmp Post (`1.2.1`)** are installed automatically alongside the Box App when deployed from Resona Lab, without wiping your existing factory/user presets (`1–50`).

## Key Features

- **Independent 2-Channel Architecture (`CH A` / `CH B`) + Shared Cab IR (`OFF` Supported)**:
  Configure **AMP** (7 models), **GATE**, **INPUT**, **OUTPUT**, **COLOR**, and **DELAY** independently per channel, feeding a shared **CAB** IR stage (3 Cab IR slots + **OFF**).
- **Low-Lag Same-Amp Switching & Visual Feedback**:
  - **Low-lag switching on the same amp**: When `CH A` and `CH B` use the same amp model, LiteAmp keeps the live NAM instance active without reloading, letting you switch channels with **minimal latency and virtually no audio dropout** (e.g., clean/crunch to boosted lead or volume/delay jump).
  - **Smart standby handling across different amps**: When switching between different amp models, LiteAmp automatically utilizes an available standby path for crossfading when device CPU/RAM allows, and preserves natural Delay tail decay even if Delay is off on the destination channel.
  - **1-Second Channel Switch Banner & White Accent**: Switching channels displays a large 1-second centered overlay banner. When both channels share the same amp model, `CH B` highlights the overlay banner and the physical RGB LED in **pure white (`WHITE`)** for instant visual confirmation.
- **16 Dedicated 2-Channel Tone Presets (`P01`–`P16`)**:
  Store, recall, and delete 16 LiteAmp-specific presets (`P01`–`P16`) holding both channels and shared Cab settings inside App storage (with 12-character ASCII naming via the Controller or MIDI SysEx).
- **Custom Pre / Post DSP Stages**:
  - **LiteAmp Pre (`1.2.1`)**: 1-knob noise gate tuned for unamplified guitar input (`OFF`, `-79` to `0 dB`), fine `0.1 dB`-step Input Gain (`-24.0` to `+12.0 dB`), and gain-linked Pre-NAM EQ.
  - **LiteAmp Post (`1.2.1`)**: High-resolution **OUTPUT** taper, **COLOR** tone shaper (`-100%` to `+100%`), 1-knob analog-voiced **DELAY** (`0`–`100%`), shared 4-Band Parametric Post EQ, plus a normalized 10 Hz DC blocker and 18 kHz Butterworth LPF to eliminate silent/gated DC offset and ultrasonic cab self-oscillation.
- **Auto Gain Match (`A -> B` / `B -> A`)**:
  Choose either `CH A` as reference (`MATCH A->B`) or `CH B` as reference (`MATCH B->A`), play the same phrase on both channels, and LiteAmp live-trims the target channel up to `±24 dB` and displays a dedicated full-screen `MATCH RESULT` view with the recommended `OUTPUT` setting (`FSW:SET OUT` applies it directly to the target channel; `CLEAR` resets compensation).
- **Live & Studio Utilities**:
  Switch audio block latency (`64` / `128` / `256` frames), choose `CONFIG AUDIO` behavior while menus are open (`MUTE` or `DRY BYPASS`, while USB/Bluetooth backing audio keeps playing), and copy tones between channels (`A -> B` / `B -> A`).
- **Built-in Creator Lab Controller, Web Utility & Full External MIDI Control**:
  Use the embedded **Creator Lab Mobile (Bluetooth MIDI)** / **Web MIDI** controller, the online **Web Utility** at <https://ta-sato-nslab.github.io/RESONABOX-LiteAmp/> (USB MIDI / Chrome Bluetooth MIDI for real-time tone & 16-preset editing, NAM/IR slot upload with browser-side IR gain match, and global settings), or any external MIDI foot controller to edit `CH A`/`CH B`, AMP/CAB, all knobs, 16 presets, 4-Band EQ, and Auto Gain Match in real time.

## Amp Models

The entire UI accent color shifts to match each amp model!

- `BuzzHigain`: Higher-gain overdrive sound with a gritty bite.
- `GreatBasspre`: Bass preamp that preserves your instrument's natural tone.
- `JetDrive`: Crisp, clear overdrive sound.
- `JuiceFuzz`: Addictive, characterful fuzz tone.
- `JuiceHigain`: High-gain tone with a slightly raw, earthy character.
- `SonicDrive`: Versatile, all-around overdrive sound.
- `VirtualFuzz`: Smooth, easy-to-use fuzz tone.

## Cabinet Models

- `Rock`: Resonant cab feel with a slightly deeper low-end weight.
- `Straight`: Transparent, close-miked cabinet sound.
- `Vintage`: Characterful cab tone with a touch of speaker breakup feel.
- `OFF`: Bypasses the cabinet IR (for power-amp or external IR setups).

## Tone Controls

- `GATE`: A simple 1-knob noise gate placed before all other processing.
- `INPUT` (`GAIN`): Input gain driving the amp. Try turning it down—not just up—to explore dynamic clean-up and response.
- `OUTPUT`: Output volume. Adjust it so the output meter does not `CLIP`.
- `COLOR`: Quick-mix preset EQ—turn it up to sit back in the mix, or turn it down to stand out.
- `DELAY`: 1-knob analog-voiced delay (`0%` = OFF) with spillover tails across channel switches.

## How to Use It

1. **Channel Switching (`CH A` / `CH B`)**: Short-press `FSW` to toggle between `CH A` and `CH B`. A 1-second channel banner pops up on every switch; if both channels use the same amp, `CH B` lights up the banner and hardware LED in **white**.
2. **Dialing In Your Tone**: Turn `KNOB` to focus `AMP`, `CAB`, `GATE`, `INPUT`, `OUTPUT`, `COLOR`, or `DELAY`, and turn `FSW` to adjust values. Using the same amp on both channels keeps the running NAM instance alive for **low-lag** channel switching; using different amps preserves standby routing and Delay tails where hardware headroom permits.
3. **16 Presets (`P01`–`P16`)**: Long-press `FSW` to open `SETTINGS`, then select `PRESETS` to load, save, or delete any of the 16 2-channel tone slots.
4. **4-Band Post EQ & Utilities**: In `SETTINGS`, toggle `GLOBAL EQ` or open `EQ SETTINGS` to edit Low / Mid 1 / Mid 2 / High bands, copy tones with `COPY CH`, switch `LATENCY`, or set `CONFIG AUDIO` (`MUTE` / `DRY BYPASS`).
5. **Auto Gain Match**: Open `SETTINGS > AUTO GAIN MATCH`, choose `MATCH A->B` or `MATCH B->A`, and play the prompt phrases on `CH A` and `CH B`. Select `CLEAR` to remove gain offset.
6. **Creator Lab Controller / Web Utility / MIDI**: Open the **Control** tab in the LIVTRA Creator Lab mobile app (Bluetooth MIDI), use the online Web Utility at <https://ta-sato-nslab.github.io/RESONABOX-LiteAmp/> (USB MIDI / Chrome Bluetooth MIDI—supports 16 presets, NAM/IR swaps with IR gain matching, and global settings; append `?demo=1` to preview without hardware), or connect via Web MIDI to edit tones remotely.

![LiteAmp Main Screen](images/main.png)

![CH B Switch Banner (Same-Amp White Accent)](images/channel-switch.png)

![SETTINGS Menu](images/settings.png)

![4-Band EQ Editor](images/eq.png)

## Controls

| Control | Main View | Settings (`SETTINGS`) | 4-Band EQ (`GLOBAL EQ`) |
| --- | --- | --- | --- |
| `KNOB` (Top Encoder) | Turn: Move focus / Click: Reset knob (cycle AMP/CAB) / Double-click: Save state | Turn: Navigate items & pages / Click: Select / Run action | Turn: Select band parameter / Hold: Back to `SETTINGS` / Double-click: Reset parameter |
| `FSW` (Bottom Encoder) | Turn: Adjust value or model / Click: Switch `CH A` ↔ `CH B` / Hold: Open `SETTINGS` | Hold: Exit to Main View | Turn: Adjust value / Click: Toggle EQ ON/OFF / Hold: Exit to Main View / Double-click: Reset parameter |

## External MIDI Quick Reference

LiteAmp responds to standard MIDI Program Change and Control Change messages (honoring the system MIDI Channel setting, default `OMNI`) as well as custom SysEx (`F0 7D 4C 41 ... F7`):

| Message | Value / Range | Function |
| --- | --- | --- |
| `PC 0` / `PC 1` | — | Switch to `CH A` (`0`) / `CH B` (`1`) |
| `PC 2`–`PC 8` | — | Select AMP model `0`–`6` on active channel |
| `CC 10` | `0–63` / `64–127` | Switch to `CH A` / `CH B` |
| `CC 11` | `0`–`2`, `3–127` | Shared `CAB` (`0`: Rock, `1`: Straight, `2`: Vintage, `>=3`: OFF) |
| `CC 12` | `0–63` / `64–127` | Output Mute OFF / ON (`CC 81 >= 64` toggles) |
| `CC 14` | `64–127` | Save current `CH A + CH B` and settings to App storage |
| `CC 15` | `0–63` / `64–127` | Copy tone (`A -> B` / `B -> A`) |
| `CC 16` | `0` / `1` / `2` / `3` | Auto Gain Match (`0`: Stop, `1`: Clear, `2`: Start `A->B`, `3`: Start `B->A`) |
| `CC 17` / `CC 18` | `0–15` | Load (`17`) / Save (`18`) Preset `P01`–`P16` |
| `CC 19` | `0–63` / `64–127` | MIDI Thru OFF / ON (forwards non-SysEx MIDI across USB / BLE / UART) |
| `CC 20–25` | `0–127` | Active CH: `AMP` (`20`), `GATE` (`21`), `INPUT` (`22`), `OUTPUT` (`23`), `COLOR` (`24`), `DELAY` (`25`) |
| `CC 30–35` / `CC 40–45` | `0–127` | Direct `CH A` (`30–35`) / `CH B` (`40–45`) knobs |
| `CC 50` / `CC 51–60` | `0–127` | 4-Band Post EQ Enable (`50`) / Freq, Gain, Q parameters (`51–60`) |

## Changes

- **1.2.1** — Swapped main-screen `OUT` (left) and `IN` (right) meters to match physical RESONA BOX jack orientation and removed the top-right latency badge; added standard MIDI CC output on knob/channel/mute/EQ/preset edits, configurable `SETTINGS > MIDI THRU` (`OFF` / `ON`, `CC 19`, SysEx `id=36`), multi-port real-time SysEx sync, standard MIDI CC/PC reception in the Creator Lab Controller & Web Utility, drag-safe slider sync, and `-`/`+` fine-step buttons.
- **1.2.0** — Added square (1:1) cover artwork for Creator Lab cards, featured the widescreen hero banner at the top of the README, and updated project metadata.
- **1.1.0** — Upgraded `INPUT` (`0.1 dB` steps) and `OUTPUT` (`0.1%` permille taper) resolution with 4-tier velocity-sensitive `FSW` encoder acceleration; reworked on-device Auto Gain Match to unmute live audio during `SETTINGS` measurement, support `±24 dB` compensation, and show a full-screen `MATCH RESULT` screen with the recommended target `OUTPUT` value (`FSW:SET OUT`); updated MIDI SysEx to protocol v2 across Box/Controller/Web Utility and streamlined the Web Utility by removing the CH A/B Auto Gain Match panel (keeping browser-side IR Gain Match).
- **1.0.0** — Initial public release for RESONA BOX (2-channel NAM amp simulator with low-lag same-amp switching, 16 presets, shared Cab IR / OFF, 1-second switch banner with white same-amp CH B accent & LED, LiteAmp Pre/Post 1.0.0 DSP modules, Auto Gain Match A↔B, 4-Band Post EQ, built-in Creator Lab Mobile/Web Controller, external MIDI support, and online Web Utility).

## License & Third-Party Notices

- **Software License**: Copyright © 2026 n-s-lab.tokyo. Built with the **Resona SDK** and licensed under the **GNU General Public License v3.0 (GPL-3.0)**. Full source code and license text are available at <https://github.com/ta-sato-nslab/RESONABOX-LiteAmp>.
- **Third-Party Font**: Embeds bitmap glyphs generated from **Chakra Petch** (Copyright 2018 The Chakra Petch Project Authors, <https://github.com/m4rc1e/Chakra-Petch.git>), licensed under the **SIL Open Font License, Version 1.1 (OFL-1.1)**. The font software remains under OFL-1.1 and may not be sold by itself.

