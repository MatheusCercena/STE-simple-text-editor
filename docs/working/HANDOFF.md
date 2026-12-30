# HANDOFF — Current Session State

* **Date:** 2026-12-29
* **Status:** READY
* **Current milestone:** M3 — WebP Image Pipeline & Lazy Loading (`v0.3.0-alpha.1`)
* **Last green commit:** `bcb42f1` (`refactor(ui): split MainWindow.cpp by subdomain`)
* **Last completed task:** `M3.3-refactor` — Split `MainWindow.cpp` (814 lines) into `MainWindow.cpp` (421), `MainWindow_Session.cpp` (213), and `MainWindow_Worker.cpp` (213)

## Build and Test Status
* **Build (`debug`):** Passing cleanly (`ste_core`, `simple-text-editor`, 21 test targets; 0 errors, 0 warnings)
* **Format (`clang-format`):** Passing cleanly on all changed `.cpp` files
* **Tests (`ctest`):** Passing (`21/21` in `debug`, 9.71 s)

## Current Open Items / Blockers
* **File-size watchlist:** `HtmlSanitizer.cpp` (699, stable), `DatabaseRepository_Nodes.cpp` (546), `NoteEditor_Formatting.cpp` (536, stable), `SidebarWidget.cpp` (533), `DatabaseWorker.cpp` (497), `NoteEditor.cpp` (487; new M3.3 logic goes in `NoteEditor_Images.cpp`).
* **TODO (M5 packaging):** Add Arch `PKGBUILD` system font deps and copy Noto `.ttf` + `OFL.txt` into `<dist>/fonts/` for the portable build.
* None blocking `M3.3`.

## Next Task
* `M3.3`: Implement viewport-based lazy loading (`QScrollBar::valueChanged`), exact placeholders in `loadResource()`, and `QCache<ImageId, QImage>` (30–50 MB)
