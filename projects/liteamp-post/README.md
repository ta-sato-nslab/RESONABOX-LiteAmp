# LiteAmp Post

Finish your amp tone with COLOR, a four-band EQ, analog-style delay and output level control.

## How to use it

1. Set Cab Mode to match your cabinet and adjust COLOR and OUTPUT.
2. Enable EQ to shape the lows, highs and two mid bands.
3. Use LiteAmp Box's gain match to compare two tones. Play a consistent passage for each measurement. Matching attenuates the louder tone by up to 18 dB.

## Controls

| Control | What it does |
| --- | --- |
| COLOR | Darkens or brightens the amp tone. |
| DELAY | Adds analog-style echoes. |
| OUTPUT | Sets output level. |
| CAB MODE | Selects cabinet level compensation. |
| MUTE | Silences the output. |
| EQ ENABLE | Enables the four-band EQ. |
| LOW HZ / LOW DB | Sets low shelf frequency and gain. |
| HIGH HZ / HIGH DB | Sets high shelf frequency and gain. |
| PEAK1 HZ / DB / Q | Sets the first mid band's frequency, gain and width. |
| PEAK2 HZ / DB / Q | Sets the second mid band's frequency, gain and width. |
| MATCH CH | Selects tone A or B for attenuation and independent delay history. |
| MATCH CMD | Starts A or B measurement, applies, clears or pauses matching. |

## Changes

- 1.1.3: Use quarter-rate histories in one 96 KiB PSRAM request.
- 1.1.2: Split delay histories into separate PSRAM requests.
- 1.1.1: A and B retain independent delay histories when switching. Outgoing echoes decay naturally.
- 1.1.0: Added four-band EQ and A/B gain matching.
- 1.0.0: First version.
