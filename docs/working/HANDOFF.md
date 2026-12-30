# HANDOFF — Current Session State

* **Date:** 2026-12-30
* **Status:** READY
* **Current milestone:** M4 — FTS5 Search, Spell Check, Backups & Export (`v0.4.0-alpha.1`)
* **Last green commit:** `dbfb7b0` (`feat(app): wire real vault lifecycle and file menu actions`)
* **Last completed task:** `M4.4b` — Permanent `DatabaseWorker` lifecycle in `main.cpp`, `SingleInstanceLock` + `PasswordDialog` + `New File` / `Open File` / `Save As` wiring in `MainWindow`, and `test_vault_lifecycle`

## Build and Test Status
* **Build (`debug`):** Passing cleanly (`ste_core`, `simple-text-editor`, 29 test targets; 0 errors, 0 warnings)
* **Format (`clang-format`):** Passing cleanly on all changed `.h`/`.cpp` files
* **Tests (`ctest`):** Passing (`29/29` in `debug`)

## Current Open Items / Blockers
* **File-size watchlist:** `MainToolbar.cpp` (1039), `NoteEditor_Images.cpp` (874, stable), `MainToolbar_Sections.cpp` (785), `NoteEditor.cpp` (755), `MainWindow.cpp` (755), `MainWindow_Session.cpp` (750), `ImageCropDialog.cpp` (719, stable), `HtmlSanitizer.cpp` (699, stable), `SpellChecker.cpp` (654), `SessionController.cpp` (641), `MainWindow_Worker.cpp` (607), `DatabaseWorker.cpp` (606), `SidebarWidget.cpp` (552).
* **TODO (M5 packaging):** Add Arch `PKGBUILD` system font deps and copy Noto `.ttf` + `OFL.txt` into `<dist>/fonts/` for the portable build.
* None blocking `M4.5`.

## Next Task
* `M4.5`: Implement Settings dialog (strict <= 4 clicks limit, FR-03), Change Password, Lock Session, and spell-check language selector (`Milestone end: v0.4.0-alpha.1`)
