# HANDOFF — Current Session State

* **Date:** 2026-12-31
* **Status:** PAUSED (deferred to native Windows PC for fast local MSVC iteration)
* **Current milestone:** M7 — Native Windows x64 Port (`M7.0`–`M7.5` implemented and pushed; `M7.6` MSVC compile polish & Windows validation paused)
* **Last pushed commit:** `27309cd` (`fix(ci): resolve VCPKG_ROOT from runner env and ensure Ninja is on PATH`)
* **Last Linux-verified green code commit:** `e5a9917` (`feat(windows): implement native Windows x64 port, packaging, and CI (M7)`)

## Build and Test Status
* **Arch Linux `debug`:** 0 warnings/errors; `ctest` **34/34 passed** (`20.81s`).
* **Arch Linux `debug-asan` (ASan + UBSan + LSan, `CCACHE_DISABLE=1`):** 0 warnings/errors; `ctest` **34/34 passed** (`26.87s`), 0 sanitizer/leak findings.
* **Windows x64 GitHub Actions (removed):** `.github/workflows/ci-windows.yml` has been removed so pushes do not trigger remote CI. Last run on commit `27309cd` before removal:
  * **Install Qt 6.8.3 (`win64_msvc2022_64`):** PASSED (`1m 25s`).
  * **Ensure Ninja & vcpkg environment (`VCPKG_ROOT` + `ninja.exe` + `cl.exe`):** PASSED.
  * **Configure (`win-release` with MSVC 2022 + Qt 6.8.3 + `vcpkg` manifest for `openssl`, `sqlcipher`, `libwebp`, `hunspell`):** PASSED.
  * **Build (`win-release`):** FAILED at target `[15/190]` in `src/ui/MainToolbar_Icons.cpp` (lines 37–41):
    * Exact MSVC error: `MainToolbar_Icons.cpp(41): cannot convert from 'QPen (__cdecl *)(QColor)' to 'QPen'` (MSVC parsed `QPen pen(QColor(Qt::white));` on line 37 as a function declaration / most vexing parse, causing `return pen;` on line 41 to fail).
    * Expected fix for this site: change `QPen pen(QColor(Qt::white));` to `QPen pen{QColor(Qt::white)};` (and check the remaining ~175 translation units locally on Windows MSVC for any similar `/permissive-` or `/W4` issues).

## Current Open Items / Blockers
* Iterating on remaining MSVC 2022 compile diagnostics via GitHub Actions is slow due to runner queue/startup overhead; user decided to pause and finish `M7.6` locally on a Windows PC.
* Windows build, tests, and packaging will be run locally on a native Windows PC; GitHub Actions CI is no longer used in this repository.
* **Deferred (`v1.1.0+`):** `M6.3` Linux portable packaging (`ADR 0008`), welcome content / quick-guide review (`ADR 0009`).

## Next Task
* Resume **`M7.6`** (see `docs/working/CURRENT_TASK.md`) on a Windows x64 machine with Visual Studio 2022 (Desktop development with C++), Qt 6.8.3 (`msvc2022_64`), Ninja, and `vcpkg`.
