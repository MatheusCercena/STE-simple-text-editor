# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M4.5`
- **Title:** Implement Settings dialog (strict <= 4 clicks limit, FR-03), Change Password, Lock Session, and spell-check language selector
- **Milestone end:** `v0.4.0-alpha.1`

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/persistence/DatabaseWorker.h`, `src/persistence/DatabaseWorker.cpp`, `src/ui/MainWindow.h`, `src/ui/MainWindow_Session.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/utils/Types.h`, `src/utils/SecureBuffer.h`, `src/persistence/SqliteConnection.h`, `src/services/SpellChecker.h`, `src/ui/MainToolbar.h`, `src/ui/NoteEditor.h`, `src/ui/PasswordDialog.h`, `src/app/SessionController.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`FR-03`, `FR-04`, `FR-12`, `FR-15`, `FR-19`, `FR-24`, `FR-26`, `NFR-16`), `docs/living/adr/0004-trash-retention-infinite-mode.md`, `CMakeLists.txt` (`STE_UI_SOURCES`), `tests/CMakeLists.txt` (test registration pattern)

## Scope and Deliverables
1. **`SettingsDialog` (`src/ui/SettingsDialog.h`, `src/ui/SettingsDialog.cpp`, `CMakeLists.txt`):**
   - Implement a pure-black (`#000000`) modal `SettingsDialog` with flat single-level navigation (e.g., `QTabWidget` or left section list + `QStackedWidget` with zero animations per ADR 0005) honoring FR-03 (<= 4 clicks: Hamburger -> Settings -> Section -> Option).
   - **Security section:**
     - Change Password controls (new password + confirmation, masked `QLineEdit::Password`, validated non-empty and matching, copied into `std::shared_ptr<SecureBuffer>` and cleared from `QLineEdit` immediately on submit per NFR-16; emits `changePasswordRequested(std::shared_ptr<SecureBuffer>)`).
     - Lock Session button (emits `lockSessionRequested()` and closes dialog).
   - **Editor & Spell Check section:**
     - Spell-check language selector (`QComboBox`) populated from installed Hunspell dictionaries (discovered via `SpellChecker`) allowing instant switching of the active dictionary, plus a concise Arch Linux install guide (e.g. `pacman -S hunspell-en_us hunspell-pt_br`) for installing additional dictionaries.
     - Toggle for "Prompt before pasting formatted HTML" (FR-15, wired to `NoteEditor::setPromptForRichPasteEnabled`).
   - **Storage & Backups section:**
     - Automatic backups on close selector (`0`–`2` copies, default `2`, FR-26).
     - Trash retention days spinbox (`0` = infinite retention per ADR 0004, default `30`, FR-12).
   - Register `src/ui/SettingsDialog.h` and `src/ui/SettingsDialog.cpp` under `STE_UI_SOURCES` in `CMakeLists.txt`.
2. **`DatabaseWorker` Rekey Hook (`src/persistence/DatabaseWorker.h`, `src/persistence/DatabaseWorker.cpp`):**
   - Add `changePassword(std::shared_ptr<SecureBuffer> newPassphrase)` slot and `passwordChanged(bool ok, const QString& error)` signal.
   - Wipe `newPassphrase` via `PassphraseWiper` RAII even on error, call `m_connection.rekey(*newPassphrase)`, and emit `passwordChanged(...)`.
3. **`MainWindow` Settings & Lock Session Wiring (`src/ui/MainWindow.h`, `src/ui/MainWindow_Session.cpp`):**
   - Wire `MainToolbar::settingsRequested()` -> `openSettingsDialog()` (with an injectable/inspectable dialog helper or non-blocking test entry point so offscreen tests can exercise it).
   - Apply selected spell-check dictionary language to `NoteEditor::spellChecker()`, rich-paste prompt toggle to `NoteEditor`, and store backup count / trash retention preferences on `MainWindow`.
   - Wire `SettingsDialog::changePasswordRequested` to `DatabaseWorker::changePassword` (forwarding `passwordChanged` signal).
   - Wire `SettingsDialog::lockSessionRequested` -> `lockSession()`: flushes pending edits (`SessionController::flushNow()`), clears in-memory cached documents and editor content, closes the database on `DatabaseWorker` (with configured backup count), and emits `sessionLocked()`.
4. **Unit & Integration Tests (`tests/test_settings_dialog.cpp`, `tests/CMakeLists.txt`):**
   - Register `test_settings_dialog` in `tests/CMakeLists.txt` with `QT_QPA_PLATFORM=offscreen`.
   - Verify `SettingsDialog` layout (pure-black styling, flat <= 4-click structure, spell-check language combo + Arch Linux install guide text, backup count / trash retention / rich-paste controls, Change Password mismatch/empty validation).
   - Verify `DatabaseWorker::changePassword()` rekeys an encrypted SQLCipher database: old passphrase fails to open, new passphrase succeeds and passes `PRAGMA quick_check` with intact nodes.
   - Verify `MainWindow::lockSession()` flushes dirty edits, clears editor/cached documents, closes the DB, and emits `sessionLocked()`.

## Files Allowed to Create/Edit
- `CMakeLists.txt`
- `src/ui/SettingsDialog.h`
- `src/ui/SettingsDialog.cpp`
- `src/persistence/DatabaseWorker.h`
- `src/persistence/DatabaseWorker.cpp`
- `src/ui/MainWindow.h`
- `src/ui/MainWindow_Session.cpp`
- `tests/CMakeLists.txt`
- `tests/test_settings_dialog.cpp`

## Acceptance Criteria (Definition of Done)
- [ ] `SettingsDialog` provides Security (Change Password, Lock Session), Editor & Spell Check (language selector + Arch install guide, rich-paste prompt), and Storage & Backups (backup count 0..2, trash retention 0=infinite) within the FR-03 <= 4-click limit.
- [ ] `DatabaseWorker::changePassword()` rekeys the open SQLCipher database via `SqliteConnection::rekey()` and wipes the passphrase buffer via RAII (FR-24, NFR-16).
- [ ] `MainWindow` wires Settings, Change Password, and Lock Session (flushing dirty edits and clearing in-memory documents before closing the DB).
- [ ] `tests/test_settings_dialog.cpp` passes; `debug` and `debug-asan` presets build with 0 errors and 0 warnings; all tests pass; milestone tag `v0.4.0-alpha.1` created.
