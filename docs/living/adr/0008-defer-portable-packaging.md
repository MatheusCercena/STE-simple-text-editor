# ADR 0008: Defer Portable Packaging to Post-`v1.0.0`

* **Status:** Accepted
* **Date:** 2026-12-30
* **Related requirements:** FR-14, FR-29, NFR-03, NFR-20; ADR 0002, ADR 0003, ADR 0006

## Context
During milestone `M6` planning, the original `v1.0.0` scope combined two distinct distribution targets:
1. A native Arch Linux build and package (`install()` rules, `.desktop`, icons, license, and `PKGBUILD`).
2. A self-contained portable release (`M6.3`: `scripts/package_portable.sh`, `$ORIGIN/lib` RPATH, `qt.conf`, bundled Qt 6 plugins/libraries, adjacent `fonts/` with Noto `.ttf` + `OFL.txt`, bundled Hunspell dictionaries, `portable.flag` detection, and isolated `ldd` validation).

Bundling Qt 6, Wayland/XCB platform plugins, SQLCipher, OpenSSL, `libwebp`, `libhunspell`, fonts, and dictionaries significantly expands packaging complexity, licensing verification, and QA matrix surface—while delaying a clean, reproducible native Arch Linux `v1.0.0` release. Meanwhile, the application core is already complete (`M0`–`M5`, `v0.5.0-beta.1`) and validated on Arch Linux.

## Decision
1. **Defer portable packaging and portable runtime hooks to post-`v1.0.0` (target: `v1.1.0`):**
   * Move `M6.3` (`scripts/package_portable.sh`, `qt.conf`, bundled libraries/plugins, fonts, dictionaries, `portable.flag`, and isolated `ldd` validation) to the **Deferred / Post-v1.0** section of `docs/working/ROADMAP.md`.
   * Preserve all technical notes and design constraints in `docs/working/archive/M6_PORTABLE_HANDOFF.md`.
2. **Focus `v1.0.0` strictly on native Arch Linux delivery:**
   * `M6.1a` / `M6.1b` implement `AppPaths` and `AppConfig` strictly for **native XDG / `QStandardPaths` resolution** (no `portable.flag` detection, no adjacent `<appDir>/settings.ini`, no portable `fonts/` or `dictionaries/` paths).
   * `M6.2` remains intact for native Arch Linux packaging (CMake `install()`, `.desktop`, icons, license, and `PKGBUILD` declaring Noto fonts and optional Hunspell dictionaries).
   * `M6.4` / `M6.5` execute final native-only validation (startup time, idle RSS, VRAM via `radeontop`, zero-network `strace`, `SPEC.md`/`README.md` review, and user sign-off for `v1.0.0`).
3. **Keep existing dormant hooks untouched where harmless:**
   * Existing CMake option `STE_PORTABLE_BUILD` (default `OFF`) and the `portable` preset in `CMakePresets.json` remain dormant and unused for `v1.0.0` until `v1.1.0` resumes.
   * Accepted ADRs (`0002`, `0003`, `0006`) remain immutable; references to portable builds in those ADRs apply once portable packaging resumes post-`v1.0.0`.
   * Existing read-only fallback checks already implemented in `FontRegistry` (`<appDir>/fonts/`) and `SpellChecker` do not need destructive removal unless they complicate native packaging.
4. **Update living specifications (`SPEC.md`, `ARCHITECTURE.md`):**
   * Mark `FR-29` and portable clauses of `FR-14`, `NFR-03`, and `NFR-20` as **Deferred to post-`v1.0.0`** rather than deleting requirements, preserving the SDD contract for future implementation.

## Impact on `v1.0.0`
* **Positive:** Smaller, lower-risk `v1.0.0` release surface; faster path to `cmake --preset release`, `ctest`, and `makepkg` validation on Arch Linux; simpler `AppPaths`/`AppConfig` implementation and tests; single QA matrix (native Arch Linux) for `v1.0.0`.
* **Negative:** USB/self-contained portable distribution (`FR-29`) is not shipped in `v1.0.0`; users wanting portable mode must wait for `v1.1.0` or build/package manually.

## Resumption Criteria (Post-`v1.0.0` / `v1.1.0`)
Portable packaging (`M6.3` / `FR-29`) should be resumed only when:
1. `v1.0.0` is tagged, installed, and verified natively on Arch Linux via `PKGBUILD` / `makepkg`.
2. Any post-release native defects in `AppPaths`, `AppConfig`, `FontRegistry`, or `SpellChecker` are closed.
3. A dedicated portable milestone (`v1.1.0`) is scheduled in `ROADMAP.md` using `docs/working/archive/M6_PORTABLE_HANDOFF.md` as the technical checklist, including license verification (`OFL.txt`, LGPL/Qt 6 notices, Hunspell dictionary licenses) and clean-environment `ldd` + runtime smoke tests.
