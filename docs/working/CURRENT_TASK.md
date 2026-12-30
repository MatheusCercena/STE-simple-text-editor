# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M4.5`
- **Title:** Implement Settings dialog (strict <= 4 clicks limit, FR-03), Encrypt Vault / Change Password, Lock Session, and spell-check language selector

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/persistence/DatabaseWorker.h`, `src/persistence/DatabaseWorker.cpp`, `src/services/SpellChecker.h`, `src/ui/MainWindow.h`, `src/ui/MainWindow_Session.cpp`, `src/ui/MainWindow_Worker.cpp`, `src/ui/PasswordDialog.h`
- **Header only (API contract — do NOT read `.cpp`):** `src/utils/Types.h`, `src/utils/SecureBuffer.h`, `src/persistence/SqliteConnection.h`, `src/app/SessionController.h`, `src/ui/MainToolbar.h`, `src/ui/NoteEditor.h`, `src/models/NodeTreeModel.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`FR-03`, `FR-12`, `FR-19`, `FR-24`, `FR-26`, `NFR-16`), `CMakeLists.txt` (`STE_UI_SOURCES`), `tests/CMakeLists.txt` (test registration pattern)

## Scope and Deliverables
1. **Async Rekey & Encrypt-Plaintext Support in `DatabaseWorker` (`src/persistence/DatabaseWorker.h`, `src/persistence/DatabaseWorker.cpp`):**
   - Add `rekeyDatabase(std::shared_ptr<SecureBuffer> newPassphrase)` slot:
     - When the open vault is already encrypted: calls `SqliteConnection::rekey(*newPassphrase)` on the worker thread.
     - When the open vault is currently **unencrypted**: encrypts the vault in-place safely (e.g., via `DatabaseExporter::exportDatabaseWithPassphrase` to a temp file + atomic replace + reopen with the new key) so users who chose "Keep without password" during onboarding can later use **Settings -> Encrypt vault with password**.
     - Emits `databaseRekeyed(bool ok, const QString& error)` and enforces `SecureBuffer` hygiene (NFR-16).
2. **`SettingsDialog` (`src/ui/SettingsDialog.h`, `src/ui/SettingsDialog.cpp`, `CMakeLists.txt`):**
   - Pure-black dark modal dialog (`#000000` / `#0D0D0D` palette consistent with `PasswordDialog` and `TrashDialog`) organized for **strict <= 4 clicks** to reach any setting (FR-03: 1. hamburger menu -> 2. Settings -> 3. section/control -> 4. change/apply; no nested sub-dialogs for basic toggles).
   - **Security section:**
     - *Encrypt vault with password* (shown when current vault is unencrypted) / *Change Password* (shown when current vault is encrypted): new password + confirmation validated with `PasswordDialog::kMinPasswordLength`..`kMaxPasswordLength`, transferring secret into `SecureBuffer` and clearing `QLineEdit`s immediately (NFR-16) — disabled when no vault is open.
     - *Lock Session* button — disabled when no vault is open.
   - **Spell Check section:**
     - Language selector (`QComboBox`) populated from installed Hunspell dictionaries discovered by `SpellChecker`, emitting a signal / returning the chosen dictionary code to switch the active `SpellChecker` language immediately.
     - Short, clear inline Arch Linux installation guide (e.g., `sudo pacman -S hunspell-en_us hunspell-pt_br`) shown inside the dialog so users know how to add more dictionaries offline.
   - **Storage / Retention & Backups section (if exposed):**
     - Trash retention setting (days, with `0` = infinite per ADR 0004) and backup rotation count (0–2 per FR-26) in flat controls.
3. **Wire `SettingsDialog`, Change Password, Lock Session, and Spell Language in `MainWindow` (`src/ui/MainWindow.h`, `src/ui/MainWindow_Session.cpp`, `src/ui/MainWindow_Worker.cpp`):**
   - Wire `MainToolbar::settingsRequested()` -> `MainWindow::openSettingsDialog()`.
   - **Change Password:** dispatch `DatabaseWorker::rekeyDatabase(newPassphrase)` and surface result via signal `passwordChanged(bool ok, const QString& error)` (and `databaseErrorOccurred` on failure).
   - **Lock Session:** flush pending edits (`SessionController::flushNow()`), close the active database on the worker, clear tree model, cached documents, and editor content, release `SingleInstanceLock`, emit `sessionLocked()`, and keep the app ready to unlock/open again cleanly.
   - **Spell Language:** apply selected Hunspell dictionary language to `NoteEditor`'s `SpellChecker` immediately.
4. **Tests (`tests/test_settings_dialog.cpp`, `tests/CMakeLists.txt`):**
   - Register `test_settings_dialog` in `tests/CMakeLists.txt` with `QT_QPA_PLATFORM=offscreen`.
   - Test `SettingsDialog` UI structure (flat <= 4-click accessibility, Arch Linux Hunspell hint text, password validation & `SecureBuffer` hygiene, disabled security buttons when no vault is open).
   - Test end-to-end **Change Password** (rekey an open vault, close, verify old password fails and new password opens it with intact data).
   - Test end-to-end **Lock Session** (flushes dirty edits, clears editor and tree model, releases `SingleInstanceLock` so another lock can acquire immediately).
   - Test **Spell-check language selector** switching between available dictionaries (or handling empty/single dictionary cleanly in headless CI).

## Files Allowed to Create/Edit
- `CMakeLists.txt`
- `src/persistence/DatabaseWorker.h`
- `src/persistence/DatabaseWorker.cpp`
- `src/ui/SettingsDialog.h`
- `src/ui/SettingsDialog.cpp`
- `src/ui/MainWindow.h`
- `src/ui/MainWindow_Session.cpp`
- `src/ui/MainWindow_Worker.cpp`
- `tests/CMakeLists.txt`
- `tests/test_settings_dialog.cpp`

## Acceptance Criteria (Definition of Done)
- [ ] `SettingsDialog` opens from hamburger menu -> Settings and reaches every option within <= 4 clicks (FR-03), with pure-black theme and zero UI animations.
- [ ] Changing password rekeys the active SQLCipher database via `DatabaseWorker::rekeyDatabase()` and `SecureBuffer` (FR-24, NFR-16); old password no longer opens the vault and new password opens it with intact data.
- [ ] Locking the session flushes pending edits, clears all in-memory note/tree content, closes the DB, and releases `SingleInstanceLock` (NFR-15).
- [ ] Spell-check language selector lists installed Hunspell dictionaries, switches the active dictionary, and displays the short Arch Linux install hint.
- [ ] `tests/test_settings_dialog.cpp` and all existing tests pass in `debug`; build has 0 errors and 0 warnings (milestone review & `debug-asan` + user sign-off happen in `M4.6`).
