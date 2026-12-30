# HANDOFF — Current Session State

* **Date:** 2026-12-30
* **Status:** READY
* **Current milestone:** M4 — FTS5 Search, Spell Check, Backups & Export (`v0.4.0-alpha.1`)
* **Last green commit:** `644406c` (`fix(export): set exact 25mm PDF page margins without Qt fallback margin`)
* **Last completed task:** `M4.4` — `PdfExporter` (white background / dark text + highlight conversion, exact 25 mm / 2.5 cm margins, embedded image preservation, atomic write), `DatabaseExporter` + `DatabaseWorker::exportDatabase()`, `MainWindow` export wiring, and `test_exporters`

## Build and Test Status
* **Build (`debug`):** Passing cleanly (`ste_core`, `simple-text-editor`, 28 test targets; 0 errors, 0 warnings)
* **Format (`clang-format`):** Passing cleanly on all changed `.h`/`.cpp` files
* **Tests (`ctest`):** Passing (`28/28` in `debug`)

## Current Open Items / Blockers
* **File-size watchlist:** `MainToolbar.cpp` (1039), `NoteEditor_Images.cpp` (874, stable), `MainToolbar_Sections.cpp` (785), `NoteEditor.cpp` (755), `MainWindow.cpp` (755), `ImageCropDialog.cpp` (719, stable), `HtmlSanitizer.cpp` (699, stable), `SpellChecker.cpp` (654), `SessionController.cpp` (641), `DatabaseWorker.cpp` (606), `MainWindow_Worker.cpp` (597), `SidebarWidget.cpp` (552), `DatabaseRepository_Nodes.cpp` (546).
* **TODO (M5 packaging):** Add Arch `PKGBUILD` system font deps and copy Noto `.ttf` + `OFL.txt` into `<dist>/fonts/` for the portable build.
* None blocking `M4.4b`.

## Next Task
* `M4.4b`: Wire real vault lifecycle in `main.cpp` and `MainWindow` (permanent `DatabaseWorker` outside `--demo`, `PasswordDialog`, `SingleInstanceLock`, and `New File` / `Open File` / `Save As`)
