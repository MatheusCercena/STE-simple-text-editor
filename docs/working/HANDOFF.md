# HANDOFF — Current Session State

* **Date:** 2026-12-29
* **Status:** READY
* **Current milestone:** M3 — WebP Image Pipeline & Lazy Loading (`v0.3.0-alpha.1`)
* **Last green commit:** `f8c82a6` (`feat(images): implement async inline image insertion with deduplication`)
* **Last completed task:** `M3.2`: Async inline image insertion (`QtConcurrent::run` + SHA-256 deduplication NFR-13) via Ctrl+V, Drag-and-Drop, and context menu

## Build and Test Status
* **Build (`debug`):** Passing cleanly (`ste_core`, `simple-text-editor`, 21 test targets; 0 errors, 0 warnings)
* **Format (`clang-format`):** Passing cleanly on all new/changed `.h`/`.cpp` files
* **Tests (`ctest`):** Passing (`21/21` in `debug`, 13.18 s)

## Current Open Items / Blockers
* **File-size watchlist:** `MainWindow.cpp` (814, scheduled next in `M3.3-refactor`), `HtmlSanitizer.cpp` (699, stable), `DatabaseRepository_Nodes.cpp` (546), `NoteEditor_Formatting.cpp` (536, stable), `SidebarWidget.cpp` (533), `DatabaseWorker.cpp` (497).
* **TODO (M5 packaging):** Add Arch `PKGBUILD` system font deps and copy Noto `.ttf` + `OFL.txt` into `<dist>/fonts/` for the portable build.
* None blocking `M3.3-refactor`.

## Next Task
* `M3.3-refactor`: Split `MainWindow.cpp` (814 lines) by subdomain (`MainWindow.cpp`, `MainWindow_Worker.cpp`, `MainWindow_Session.cpp`) per `CONVENTIONS.md` §2.1
