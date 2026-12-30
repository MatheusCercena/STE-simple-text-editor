# HANDOFF — Current Session State

* **Date:** 2026-12-30
* **Status:** READY
* **Current milestone:** M4 — FTS5 Search, Spell Check, Backups & Export (`v0.4.0-alpha.1`)
* **Last green commit:** `bab5493` (`feat(persistence): implement BackupService and DatabaseWorker backup hooks`)
* **Last completed task:** `M4.3` — `BackupService` (encrypted `VACUUM INTO` snapshot, `.tmp` + `fsync` + atomic `rename()`, rotation up to 2 copies, `DatabaseWorker::createBackup()` + close-time backup hook, `test_backup_service`)

## Build and Test Status
* **Build (`debug`):** Passing cleanly (`ste_core`, `simple-text-editor`, 27 test targets; 0 errors, 0 warnings)
* **Format (`clang-format`):** Passing cleanly on all changed `.h`/`.cpp` files
* **Tests (`ctest`):** Passing (`27/27` in `debug`)

## Current Open Items / Blockers
* **File-size watchlist:** `MainToolbar.cpp` (1039), `NoteEditor_Images.cpp` (874, stable), `MainToolbar_Sections.cpp` (785), `NoteEditor.cpp` (755), `MainWindow.cpp` (755), `ImageCropDialog.cpp` (719, stable), `HtmlSanitizer.cpp` (699, stable), `SpellChecker.cpp` (654), `SessionController.cpp` (641), `MainWindow_Worker.cpp` (597), `DatabaseWorker.cpp` (575), `SidebarWidget.cpp` (552), `DatabaseRepository_Nodes.cpp` (546).
* **TODO (M4.5 Settings):** Add spell-check language selector to switch among installed Hunspell dictionaries plus a short Arch Linux install guide.
* **TODO (M5 packaging):** Add Arch `PKGBUILD` system font deps and copy Noto `.ttf` + `OFL.txt` into `<dist>/fonts/` for the portable build.
* None blocking `M4.4`.

## Next Task
* `M4.4`: Implement `PdfExporter` (white background / dark text conversion, FR-27) and `DatabaseExporter` (WAL checkpoint + export, FR-28)
