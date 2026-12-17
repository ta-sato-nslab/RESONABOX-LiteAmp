# LiteAmp Pre

<!--
  This README is the project's page in Creator Lab. Resona Lab uploads it with every
  release, so write it for players, not developers (developer notes go in DEVELOPING.md).
  Keep it current: when controls or behaviour change, update "How to use it" and "Controls".
  Images: put them in images/ and add a Markdown image link to a relative path such as images/screen.png.
  Comments like this one are not shown on the page.
-->

LiteAmp Pre shapes the signal before the NAM stage with an input gate, gain and gain-linked EQ.

## How to use it

1. Set INPUT to drive the NAM stage and shape the guitar tone.
2. Raise GATE to suppress quiet input noise. Enable BASS MODE for full-range operation.
3. ACTIVE fades the output over 12 ms when switching on or off.
4. Enable FADER to use this module after a NAM stage as a transparent output fader.

## Controls

| Control | What it does |
| --- | --- |
| GATE | Input gate threshold. Zero disables the gate. |
| INPUT | Input gain from −24 to +12 dB. Also controls the guitar EQ. |
| BASS MODE | Bypasses the guitar EQ for full-range use. |
| ACTIVE | Switches output on or off with a 12 ms fade. |
| FADER | Bypasses gate and EQ for post-NAM gain-only fading. |

## Changes

- 1.1.0: Added 12 ms linear ACTIVE fades and a transparent post-NAM FADER mode.
- 1.0.0: First version.
