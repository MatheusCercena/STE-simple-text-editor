# HANDOFF — Current Session State

* **Date:** 2026-12-30
* **Status:** READY
* **Current milestone:** M6 — Native Arch Distribution & Release (`v1.0.0`)
* **Last green commit:** `4c232fb` (`perf(app): apply wave-2 memory optimizations (#1-#12)`)
* **Last completed step:** SDD scope refactor deferring portable packaging (`M6.3` / `FR-29`) to post-`v1.0.0` (`ADR 0008`)

## Build and Test Status
* **Docs-only refactor:** No production code or CMake build files modified in this step; prior green checks remain:
* **Format & Allocator Audit:** `clang-format --dry-run --Werror` clean; `malloc_trim`/`mallopt`/`<malloc.h>` strictly in `src/utils/MemoryTuning.cpp`
* **Debug (`debug`):** 32/33 passed first run; `test_exporters` flake passed on immediate rerun (`1/1`)
* **ASan/LSan (`debug-asan`):** Passing (`33/33`, 0 errors/warnings/leaks)
* **Release (`release`):** Passing (`33/33`, `O3 + LTO`)

## Current Open Items / Blockers
* **Decision recorded (`ADR 0008`):** `v1.0.0` targets native Arch Linux only; portable mode (`M6.3`, `portable.flag`, adjacent INI/fonts/dicts) is deferred to `v1.1.0+` — handoff saved in `docs/working/archive/M6_PORTABLE_HANDOFF.md`.
* **Deferred cleanup / note:** `CMakeLists.txt` still has `VERSION 0.0.1` and no `install()` rules (handled in `M6.2`); `MainWindow.cpp:399` mentions portable mode in missing-dictionary dialog.
* **Untracked:** `ste_gui_report.txt` and `ste_gui_session.zst` remain untracked (do not commit).

## Next Steps (to `v1.0.0` Native Arch Build)
* `M6.1a` (active): Implement native XDG `AppPaths` and `AppConfig` (`QStandardPaths`, `QSettings::IniFormat`) + unit tests.
* `M6.1b` -> `M6.2` (`install()`, `.desktop`, icons, `PKGBUILD`) -> `cmake --preset release`, `ctest --preset release --output-on-failure`, `makepkg` -> `M6.4` -> `M6.5` (`v1.0.0`).
