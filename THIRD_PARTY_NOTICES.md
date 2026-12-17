# Third-Party Notices & Asset Terms

## Software License

- **LiteAmp** (`projects/liteamp-box`), **LiteAmp Pre** (`projects/liteamp-box/algorithms/liteamp-pre`), **LiteAmp Post** (`projects/liteamp-box/algorithms/liteamp-post`), **Embedded Controller** (`projects/liteamp-box/controller`), and **Web Utility** (`web/`)
  - Copyright © 2026 n-s-lab.tokyo
  - Licensed under the **GNU General Public License v3.0 (GPL-3.0)**. See [`LICENSE`](LICENSE).
  - Built using the **Resona SDK** (Copyright © 2026 Livtra Technology Co., Ltd., licensed under GNU GPL-3.0).

> Note: **LIVTRA Creator Lab** itself (`ResonaLab/`, not included in this repository) is proprietary software owned by Livtra Technology Co., Ltd. and is not redistributed here.

---

## Embedded Fonts

- **Chakra Petch** (embedded bitmap font headers `projects/liteamp-box/src/font_chakra10.h` and `font_chakra13.h`)
  - Source: <https://github.com/m4rc1e/Chakra-Petch.git>
  - Copyright 2018 The Chakra Petch Project Authors
  - Licensed under the **SIL Open Font License, Version 1.1 (OFL-1.1)**.
  - The full license text is included alongside the font headers at:
    - [`projects/liteamp-box/src/font_chakra10.LICENSE.txt`](projects/liteamp-box/src/font_chakra10.LICENSE.txt)
    - [`projects/liteamp-box/src/font_chakra13.LICENSE.txt`](projects/liteamp-box/src/font_chakra13.LICENSE.txt)
  - In accordance with OFL-1.1 Section 5, the embedded font software remains licensed under OFL-1.1 (not relicensed under GPL-3.0) and may not be sold by itself.

---

## Model & Cab IR Assets

- **LiteAmp Bundled NAM Models & Cab IRs** (`web/assets/models/nam/*.na2l`, `web/assets/models/ir/*.bin`, `web/assets/models/manifest.json`)
  - Copyright © 2026 n-s-lab.tokyo
  - These pre-converted binary asset files (`7` A2-Lite `.na2l` amp captures and `3` 48 kHz 1024-sample `.bin` Cab IR files) are bundled in the Web Utility so users can optionally install them into any RESONA BOX slots via Web MIDI / Bluetooth MIDI. Raw `.nam` and `.wav` source files are excluded from the repository.
  - Note that model asset files are **not** installed automatically by the compiled Resona Community Box App package (`.resona-app`); LiteAmp works directly with whatever NAM / IR models already exist in the Box's 30 slots, and the bundled models can be uploaded anytime from the Web Utility.
