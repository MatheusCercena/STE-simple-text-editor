# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M2.4b`
- **Title:** Wire `SessionController` into `MainWindow` (node switching, light hibernation NFR-17, `closeEvent` flush) and add discreet save status indicator (FR-07)

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/ui/MainWindow.h`, `src/ui/MainWindow.cpp`, `src/ui/MainToolbar.h`, `src/ui/MainToolbar.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/app/SessionController.h`, `src/services/NoteCache.h`, `src/ui/NoteEditor.h`, `src/ui/SidebarWidget.h`, `src/persistence/DatabaseWorker.h`, `src/utils/Types.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`FR-07`, `FR-08`, `NFR-17`), `docs/living/ARCHITECTURE.md` (Section 4.3 & Section 4.4), `tests/CMakeLists.txt` (test registration block)

## Scope and Deliverables
1. Add a discreet save status indicator to `MainToolbar` (`src/ui/MainToolbar.h/.cpp`) preserving the 3-element layout (FR-08, no separate status bar): displays `SessionController::SaveState` (`Clean` / subtle or empty, `Dirty` / pending changes, `Saving`, `Saved` with `HH:mm:ss` timestamp, or `Error` with tooltip/error detail) per FR-07.
2. Wire `SessionController` into `MainWindow` (`src/ui/MainWindow.h/.cpp`):
   - Instantiate and own `SessionController` connected to `DatabaseWorker`, with a snapshot provider reading HTML/plainText (and image IDs placeholder `{}`) from `NoteEditor`.
   - Connect `SidebarWidget` node selection to `SessionController::selectNode()`, `SessionController::noteContentReady` to populate `NoteEditor` (suppressing spurious `markDirty` during programmatic load), and `NoteEditor` document modification to `SessionController::markDirty()`.
   - Invalidate deleted/trashed nodes via `SessionController::invalidateNode()` and call `SessionController::clearSession()` when closing/switching databases.
   - Connect `SessionController::statusChanged` to the `MainToolbar` discreet save status indicator.
   - Override `MainWindow::changeEvent(QEvent*)` to detect `QEvent::WindowStateChange` and call `SessionController::handleMinimized()` / `handleRestored()` (NFR-17) without closing SQLCipher or clearing `NoteCache`.
   - Override `MainWindow::closeEvent(QCloseEvent*)` to trigger `SessionController::flushNow()` (and wait briefly for an in-flight save if needed before closing the database worker).
3. Add headless offscreen tests in `tests/test_session_wiring.cpp` (registered in `tests/CMakeLists.txt` with `QT_QPA_PLATFORM=offscreen`) verifying node switching + caching, dirty tracking + FR-07 toolbar status updates, NFR-17 minimize/restore hibernation hooks via `QEvent::WindowStateChange`, and `closeEvent` flush.

## Files Allowed to Create/Edit
- `src/ui/MainToolbar.h`
- `src/ui/MainToolbar.cpp`
- `src/ui/MainWindow.h`
- `src/ui/MainWindow.cpp`
- `tests/test_session_wiring.cpp`
- `tests/CMakeLists.txt`

## Acceptance Criteria (Definition of Done)
- [ ] `MainToolbar` discreetly displays save status (`Dirty`, `Saving`, `Saved` with timestamp, `Error`) per FR-07 while preserving the 3-element layout (FR-08).
- [ ] `MainWindow` delegates note switching, caching, dirty tracking, and auto-save to `SessionController` without spurious dirty flags on programmatic note load.
- [ ] `MainWindow::changeEvent` invokes `handleMinimized()` / `handleRestored()` (NFR-17) and `closeEvent` flushes pending changes before shutdown.
- [ ] `tests/test_session_wiring.cpp` is registered in `tests/CMakeLists.txt` (with `QT_QPA_PLATFORM=offscreen`) and passes cleanly.
- [ ] Build has 0 errors and 0 warnings; all tests pass.
