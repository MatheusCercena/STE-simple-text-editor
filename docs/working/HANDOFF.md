# HANDOFF — Current Session State

* **Date:** 2026-12-29
* **Status:** READY
* **Current milestone:** M2 — Text Editor, Layout & Auto-Save (`v0.2.0-alpha.1`)
* **Last green commit:** `6d92711` (`feat(ui): implement HeadingIndex and sidebar outline navigation`)
* **Last completed task:** `M2.5a`: Implemented `HeadingIndex`, debounced dark outline list in `SidebarWidget` (300 ms), `MainWindow` wiring to `NoteEditor::jumpToBlock`, and offscreen tests

## Build and Test Status
* **Build (`debug`):** Passing cleanly (`ste_core`, `simple-text-editor`, 18 test targets; 0 errors, 0 warnings)
* **Format (`clang-format`):** Passing cleanly on all changed `.h`/`.cpp` files
* **Tests (`ctest`):** Passing (`18/18` in `debug`, 6.09 s)

## Current Open Items / Blockers
* **Refactoring watch (non-blocking):** `DatabaseRepository.cpp` (1449), `NoteEditor.cpp` (733), `MainWindow.cpp` (715), `HtmlSanitizer.cpp` (699), `SidebarWidget.cpp` (523), `DatabaseWorker.cpp` (497). Re-audit at M2 end before M3.
* **TODO (M5 packaging):** Add Arch `PKGBUILD` system font deps and copy Noto `.ttf` + `OFL.txt` into `<dist>/fonts/` for the portable build.
* None blocking `M2.5b`.

## Next Task
* `M2.5b`: Implement curated special-character picker (FR-16, 150–200 symbols) in `MainToolbar` and `NoteEditor` with offscreen tests (`Milestone end: v0.2.0-alpha.1`)
