# HANDOFF — Current Session State

* **Date:** 2026-12-29
* **Status:** READY
* **Current milestone:** M3 — WebP Image Pipeline & Lazy Loading (`v0.3.0-alpha.1`)
* **Last green commit:** `f2de1d2` (`perf(images): coalesce paste bursts, normalize 3s clipboard cache, and fix dark PNG preview`)
* **Last completed task:** `M3.2` + follow-up optimizations (in-flight burst coalescing, 3s normalized `<= 1280px` COW clipboard cache, white-background heuristic applied to live preview)

## Build and Test Status
* **Build (`debug` & `debug-asan`):** Passing cleanly (`ste_core`, `simple-text-editor`, 21 test targets; 0 errors, 0 warnings)
* **Format (`clang-format`):** Passing cleanly on all new/changed `.h`/`.cpp` files
* **Tests (`ctest`):** Passing (`21/21` in `debug`, 7.56 s; `test_image_pipeline` + `test_image_insertion` passing in `debug-asan` with 0 leaks)

## Current Open Items / Blockers
* **File-size watchlist:** `MainWindow.cpp` (814, scheduled next in `M3.3-refactor`), `HtmlSanitizer.cpp` (699, stable), `DatabaseRepository_Nodes.cpp` (546), `NoteEditor_Formatting.cpp` (536, stable), `SidebarWidget.cpp` (533), `DatabaseWorker.cpp` (497).
* **TODO (M5 packaging):** Add Arch `PKGBUILD` system font deps and copy Noto `.ttf` + `OFL.txt` into `<dist>/fonts/` for the portable build.
* None blocking `M3.3-refactor`.

## Next Task
* `M3.3-refactor`: Split `MainWindow.cpp` (814 lines) by subdomain (`MainWindow.cpp`, `MainWindow_Worker.cpp`, `MainWindow_Session.cpp`) per `CONVENTIONS.md` §2.1
