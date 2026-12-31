# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M6.4a`
- **Title:** Final native requirements audit, `README.md` documentation, and native release smoke check

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `README.md`
- **Header only (API contract — do NOT read `.cpp`):** `src/app/AppPaths.h`, `src/app/AppConfig.h`, `packaging/arch/PKGBUILD`, `packaging/simple-text-editor.desktop`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (check `FR-01`..`FR-29` and `NFR-01`..`NFR-22` status/compliance), `docs/living/adr/0006-curated-noto-fonts-external-loading.md`, `docs/living/adr/0008-defer-portable-packaging.md`

## Scope and Deliverables
1. **Requirements audit (`docs/living/SPEC.md`):**
   - Review all native `v1.0.0` `FR-*` and `NFR-*` items against the implemented codebase and `ADR 0008` (keeping `FR-29` and portable clauses marked as deferred to post-`v1.0.0`).
   - Record any factual discrepancies found; do **not** invent product decisions or edit code in this task.
2. **Update `README.md` for `v1.0.0` native Arch Linux release:**
   - Document features, architecture/stack summary (C++20, Qt 6 Widgets, SQLCipher, `libwebp`, `libhunspell`), Arch Linux dependencies (`noto-fonts`, optional Hunspell dictionaries), build/test instructions (`cmake --preset release`, `ctest --preset release`), CMake install & `makepkg` instructions (`packaging/arch/PKGBUILD`), and native XDG data/config paths (`AppPaths`).
   - Explicitly note portable packaging (`FR-29`) is deferred to post-`v1.0.0` (`ADR 0008`).
3. **Final native release smoke check (headless/automated, bounded with `timeout`):**
   - Run `build/release/simple-text-editor` with a short `timeout` under `QT_QPA_PLATFORM=offscreen` (or note if display server is unavailable) to measure cold startup time and idle RSS (`/usr/bin/time -v` or `/proc/<pid>/status`).
   - Run `strace -f -e trace=network` on a timed launch to verify zero network syscalls (`FR-23`).
   - Run `radeontop` only if available and non-blocking; otherwise document why it was skipped (e.g., headless/sandbox).
   - Check `makepkg` offline package metadata/sanity if not already validated.
   - Report exact measured values in the final report and `HANDOFF.md` (and note any GUI/VRAM checks the user should run manually).

## Files Allowed to Create/Edit
- `README.md`
- `docs/living/SPEC.md` *(only if a factual wording correction is strictly needed)*

## Acceptance Criteria (Definition of Done)
- [ ] Every native `v1.0.0` `FR-*`/`NFR-*` in `docs/living/SPEC.md` is audited and verified or explicitly flagged for user review.
- [ ] `README.md` accurately documents the native Arch Linux `v1.0.0` build, tests, `PKGBUILD`, dependencies, XDG paths, and deferred portable mode.
- [ ] Release smoke check captures cold startup time, idle RSS, and `strace` zero-network result (no uncaught crashes or network syscalls).
- [ ] No source code regressions; `git status` contains only allowed docs edits.
