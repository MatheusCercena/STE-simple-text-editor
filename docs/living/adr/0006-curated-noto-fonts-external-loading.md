# ADR 0006: Curated Noto Font Set and External Loading Strategy

* **Status:** Accepted
* **Date:** 2026-12-29
* **Related requirements:** FR-14 (amended), FR-29, NFR-04

## Context
FR-14 originally specified offering 1 to 2 bundled fonts per category across four categories (`sans-serif`, `serif`, `monospace`, and `cursive`) embedded in the executable or bundled folder. Embedding multiple font files directly inside the repository and executable via `resources.qrc` inflates binary size, complicates licensing/asset maintenance in git, and adds unnecessary footprint for the portable build. The `cursive` category also adds UI clutter and maintenance surface without strong utility for a minimalist hierarchical note editor.

## Decision
1. **Remove the `cursive` category** and keep **exactly 1 curated font per style** across 3 categories, exclusively using the **Noto** family with **DejaVu** and generic system fallbacks:
   * **Sans-serif:** `Noto Sans` (fallback: `DejaVu Sans`, `sans-serif`)
   * **Serif:** `Noto Serif` (fallback: `DejaVu Serif`, `serif`)
   * **Monospace:** `Noto Sans Mono` (fallback: `DejaVu Sans Mono`, `monospace`)
2. **Default editor typography and zoom:**
   * Default font family: `Noto Sans` (fallback: `DejaVu Sans`, `sans-serif`)
   * Default font size: `11 pt`
   * Default zoom: `100%` (clamped range `50%`–`200%`, step increment `10%`)
3. **External loading strategy (no `.ttf` files in git or `resources.qrc`):**
   * Do **not** embed font files in the executable via `resources.qrc` and do **not** commit `.ttf`/`.otf` files to the repository.
   * **Centralized registry (`FontRegistry`):** At initialization, check `<applicationDirPath>/fonts/`. If it exists, load any `.ttf`/`.otf` files found there via `QFontDatabase::addApplicationFont()`. Otherwise resolve directly through installed system fonts with DejaVu and generic fallbacks.
   * **Native Arch Linux package (M5):** Depend on system font packages in the future `PKGBUILD` (with DejaVu/generic fallback active immediately).
   * **Portable build (M5):** Ship an adjacent `fonts/` directory containing the Noto `.ttf` files and `OFL.txt` next to the executable.

## Alternatives Considered and Rejected
* **Embedding `.ttf` files in `resources.qrc`:** increases binary size and git repository weight, duplicates fonts already available on Arch Linux systems, and complicates asset updates.
* **Keeping the `cursive` category or 2+ fonts per category:** adds selector clutter, extra binary/package weight, and unnecessary maintenance for little practical gain.

## Consequences
* **Positive:** Clean repository (no binary font assets), smaller native executable, zero startup overhead when system fonts are used, predictable visual fallback chain, and self-contained appearance in portable mode via the adjacent `fonts/` folder.
* **Negative:** The native Arch package requires declaring the Noto/DejaVu font packages in `PKGBUILD`, and the portable packaging script in M5 must copy the `.ttf` files and `OFL.txt` into `<dist>/fonts/`.
