# HANDOFF — Current Session State

* **Date:** 2026-12-30
* **Status:** READY
* **Current milestone:** M4 — FTS5 Search, Spell Check, Backups & Export (`v0.4.0-alpha.1`)
* **Last green commit:** `8d813f0` (`feat(ui): implement image crop dialog, zoom viewer, and editor wiring`)
* **Last completed task:** `M3.4b` — Modal `ImageCropDialog` (`QPainter`), `ImageZoomDialog`, `NoteEditor::replaceInlineImage()` + `MainWindow` async wiring, and milestone tag `v0.3.0-alpha.1`

## Build and Test Status
* **Build (`debug` & `debug-asan`):** Passing cleanly (`ste_core`, `simple-text-editor`, 24 test targets; 0 errors, 0 warnings)
* **Format (`clang-format`):** Passing cleanly on all changed `.h`/`.cpp` files
* **Tests (`ctest`):** Passing (`24/24` in `debug` 8.77 s; `24/24` in `debug-asan` 12.90 s)

## Current Open Items / Blockers
* **File-size watchlist:** `NoteEditor_Images.cpp` (874, stable post-M3), `ImageCropDialog.cpp` (719, stable), `HtmlSanitizer.cpp` (699, stable), `SessionController.cpp` (641), `DatabaseRepository_Nodes.cpp` (546), `SidebarWidget.cpp` (543), `NoteEditor_Formatting.cpp` (536, stable), `NoteEditor.cpp` (526), `NoteDocument.cpp` (525), `DatabaseWorker.cpp` (501).
* **TODO (M5 packaging):** Add Arch `PKGBUILD` system font deps and copy Noto `.ttf` + `OFL.txt` into `<dist>/fonts/` for the portable build.
* None blocking `M4.1`.

## Next Task
* `M4.1`: Implement integrated toolbar search (150–200 ms debounce, current node vs. all nodes via FTS5, next/previous buttons, FR-20)
