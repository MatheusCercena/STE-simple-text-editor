# HANDOFF — Current Session State

* **Date:** 2026-12-30
* **Status:** READY
* **Current milestone:** M4 — FTS5 Search, Spell Check, Backups & Export (`v0.4.0-alpha.1`)
* **Last green commit:** `3240c00` (`feat(spell): implement on-demand libhunspell spell checker and toolbar toggle`)
* **Last completed task:** `M4.2` — On-demand `SpellChecker` (`libhunspell` + `QSyntaxHighlighter`), `NoteEditor` context-menu suggestions/ignore, `MainToolbar` `ABC` toggle wired in `MainWindow`, and `test_spell_checker`

## Build and Test Status
* **Build (`debug`):** Passing cleanly (`ste_core`, `simple-text-editor`, 26 test targets; 0 errors, 0 warnings)
* **Format (`clang-format`):** Passing cleanly on all changed `.h`/`.cpp` files
* **Tests (`ctest`):** Passing (`26/26` in `debug`, 22.60 s)

## Current Open Items / Blockers
* **File-size watchlist:** `MainToolbar.cpp` (1039), `NoteEditor_Images.cpp` (874, stable), `MainToolbar_Sections.cpp` (785), `NoteEditor.cpp` (762), `ImageCropDialog.cpp` (719, stable), `HtmlSanitizer.cpp` (699, stable), `MainWindow.cpp` (668), `SessionController.cpp` (641), `MainWindow_Worker.cpp` (597), `SidebarWidget.cpp` (552), `DatabaseRepository_Nodes.cpp` (546), `NoteEditor_Formatting.cpp` (536, stable).
* **TODO (M5 packaging):** Add Arch `PKGBUILD` system font deps and copy Noto `.ttf` + `OFL.txt` into `<dist>/fonts/` for the portable build.
* None blocking `M4.3`.

## Next Task
* `M4.3`: Implement `BackupService` (Online Backup API, up to 2 rotated copies, `.tmp` + atomic `rename()`, FR-26/NFR-19)
