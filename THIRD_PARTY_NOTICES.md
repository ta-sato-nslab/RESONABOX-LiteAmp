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

- **LiteAmp NAM Models & Cab IRs** (`library/nam/liteamp/*.nam`, `library/ir/liteamp/*.wav`)
  - Copyright © 2026 n-s-lab.tokyo
  - These audio data files (`7` NAM captures and `3` Cab IR WAV files) are separate asset files bundled in the source repository for convenience, distinct from the GPL-3.0 software source code.
  - Note that `.nam` / `.wav` asset files are **not** bundled inside the compiled Resona Community package (`.resona-app`); users load them into RESONA BOX model slots separately.
