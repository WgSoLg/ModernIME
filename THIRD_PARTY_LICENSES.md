# ModernIME Composite Licensing & Third-Party Notices

`SPDX-License-Identifier: LGPL-2.1-or-later AND MIT AND CC-BY-3.0`

ModernIME's own source code is licensed under the **GNU Lesser General Public License v2.1 or later (`LGPL-2.1-or-later`)** — see [LICENSE](LICENSE) for the verbatim license text.

Because the repository and binary packages bundle offline lexical datasets, language models, component decomposition tables, and an adapted GNOME Shell extension from open-source projects, ModernIME as a combined distribution carries the composite license above and preserves all upstream copyright notices, license texts, and modification disclosures below.

---

## 1. ModernIME First-Party Source Code, Assets & Documentation

- **Paths**: `core/`, `algorithm/`, `adapter/`, `ui/`, `tools/`, `config/`, `scripts/`, `packaging/`, `cmake/`, `tests/`, `website/`, `docs/`, `data/dictionaries/`, `data/pinyin/modernime-hotwords.raw`
- **Copyright**: Copyright (C) 2026 ModernIME Contributors
- **License**: `LGPL-2.1-or-later`
- **Full License Text**: [LICENSE](LICENSE)

---

## 2. Offline Pinyin Knowledge Dictionary

- **Paths**:
  - `data/pinyin/modernime-knowledge.tsv`
  - `data/pinyin/modernime-knowledge.raw`
  - `share/modernime/pinyin/modernime-knowledge.dict` (compiled binary dictionary in packages)
- **License**: Derived compilation retaining each upstream source's original license (`CC-BY-4.0`, `GPL-3.0-only`, `CC-BY-SA-4.0`, `MIT`, with ModernIME curated additions under `LGPL-2.1-or-later`).
- **Upstream Sources & Attributions**:
  - **RIME-LMDG (万象词库)**: `amzxyz/RIME-LMDG` (commit `d378e94aa12300b47e7a6303016de5a2b9ce95ee`) — `CC-BY-4.0` ([data/pinyin/licenses/CC-BY-4.0.txt](data/pinyin/licenses/CC-BY-4.0.txt))
  - **rime-ice (雾凇拼音)**: `iDvel/rime-ice` (commit `da1fbe602e38f26db846fa10120ee64c2b0324c0`) — `GPL-3.0-only` ([data/pinyin/licenses/GPL-3.0.txt](data/pinyin/licenses/GPL-3.0.txt))
  - **CC-CEDICT / MDBG**: snapshot `2026-10-11T08:29:27Z` — `CC-BY-SA-4.0` ([data/pinyin/licenses/CC-BY-SA-4.0.txt](data/pinyin/licenses/CC-BY-SA-4.0.txt))
  - **jieba**: `fxsjy/jieba` (commit `67fa2e36e72f69d9134b8a1037b83fbb070b9775`) — Copyright (c) 2012-2020 Sun Junyi (`MIT`)
  - **THUOCL**: `thunlp/THUOCL` (commit `a30ce79d895d01ab5132a5c74c29703ff7efb4cc`) — Copyright (c) 2018 THUNLP (`MIT`)
  - **China-idiom**: `sfyc23/China-idiom` (commit `78606b0294a22e798633c4469a4009b78ad60f26`) — Copyright (c) 2019 Thunder Bouble (`MIT`)
  - **python-pinyin**: `mozillazg/python-pinyin` (commit `8595294b1a97845e30f11ecfdb3caa4e61ac398`) — Copyright (c) 2016 mozillazg, 闲耘 `<hotoo.cn@gmail.com>` (`MIT`)
- **Modifications & Checksums**: Normalized to simplified headwords, toneless full pinyin, bounded normalized frequencies, and cross-validated polyphonic readings (English definitions from CC-CEDICT were not copied). Exact commit SHAs, SHA-256 checksums, and processing notes are documented in [data/pinyin/THIRD_PARTY_NOTICES.md](data/pinyin/THIRD_PARTY_NOTICES.md) and [data/pinyin/SOURCES.json](data/pinyin/SOURCES.json).

---

## 3. Offline English Definition Dictionary

- **Path**: `data/pinyin/modernime-english-dict.bin`
- **Upstream Source**: `skywind3000/ECDICT` — Copyright (c) Lin Wei / Skywind
- **License**: `MIT` (verbatim text below)

---

## 4. Offline Context Language Model

- **Paths**:
  - `data/pinyin/lm_sc.arpa-20260629.tar.zst`
  - `share/modernime/pinyin/modernime-context.lm` (compiled binary model in packages)
- **Upstream Source**: `fcitx/libime` (`lm_sc.arpa-20260629.tar.zst`)
- **Copyright**: Copyright 2022–2026 CSSlayer `<wengxt@gmail.com>`
- **License**: `LGPL-2.1-or-later` ([data/pinyin/licenses/LGPL-2.1.txt](data/pinyin/licenses/LGPL-2.1.txt))

---

## 5. Offline Component Decomposition & Stroke Lookup Data

- **Component Lookup (`data/components/component_lookup.tsv`)**:
  - **chaizi (`chaizi-jt.txt`)**: `kfcd/chaizi` (commit `e177ab54ce4edf255315a60593ffecbd8167e96b`) — Copyright (c) 2015 開放詞典 — `CC-BY-3.0` ([data/components/upstream/chaizi.LICENSE](data/components/upstream/chaizi.LICENSE))
  - **pinyin-data (`pinyin.txt`)**: `mozillazg/pinyin-data` (commit `fe29ad32bdf352b31a02b9936e537f575432e9a6`) — Copyright (c) 2016 mozillazg — `MIT` ([data/components/upstream/pinyin.LICENSE](data/components/upstream/pinyin.LICENSE))
- **Stroke Filter (`data/components/stroke_lookup.txt`)**:
  - **fcitx5-chinese-addons (`py_stroke.mb`)**: `fcitx/fcitx5-chinese-addons` — Copyright CSSlayer `<wengxt@gmail.com>` — `LGPL-2.1-or-later` ([data/components/upstream/stroke.LICENSE](data/components/upstream/stroke.LICENSE))
- **Transformations & Verification**: Detailed provenance, SHA-256 checksums, and modification records are preserved in [data/components/数据来源与许可.md](data/components/数据来源与许可.md).

---

## 6. Bundled GNOME Shell Kimpanel Extension

- **Path**: `data/extensions/kimpanel@kde.org/`
- **Upstream Source**: Derived from KDE Kimpanel / `gnome-shell-extension-kimpanel` (`kimpanel@kde.org`)
- **Copyright**: Copyright (C) KDE Kimpanel / `gnome-shell-extension-kimpanel` contributors and ModernIME Contributors
- **License**: `GPL-2.0-or-later`
- **Notes**: Adapted with GNOME Shell 45–49 compatibility fixes and ModernIME panel integration under `modernime-panel@sunshine134679.github.io`.

---

## MIT License (Bundled Derived Lexical Data)

```text
Copyright (c) 2012-2020 Sun Junyi (jieba)
Copyright (c) 2018 THUNLP (THUOCL)
Copyright (c) 2019 Thunder Bouble (China-idiom)
Copyright (c) 2016 mozillazg, 闲耘 <hotoo.cn@gmail.com> (python-pinyin / pinyin-data)
Copyright (c) Lin Wei / Skywind (ECDICT)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```
