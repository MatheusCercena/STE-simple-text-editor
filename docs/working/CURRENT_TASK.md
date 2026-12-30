# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M4.4b`
- **Title:** Wire real vault lifecycle in `main.cpp` and `MainWindow` (permanent `DatabaseWorker` outside `--demo`, `PasswordDialog`, `SingleInstanceLock`, and `New File` / `Open File` / `Save As`)

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/main.cpp`, `src/ui/MainWindow.h`, `src/ui/MainWindow_Session.cpp`, `src/ui/MainWindow_Worker.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/utils/Types.h`, `src/utils/SecureBuffer.h`, `src/app/SingleInstanceLock.h`, `src/app/SessionController.h`, `src/persistence/DatabaseWorker.h`, `src/persistence/SqliteConnection.h`, `src/ui/MainToolbar.h`, `src/ui/PasswordDialog.h`, `src/models/NodeTreeModel.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`FR-24`, `FR-28`, `NFR-15`, `NFR-16`), `tests/CMakeLists.txt` (test registration pattern)

## Scope and Deliverables
1. **Permanent `DatabaseWorker` Lifecycle in `src/main.cpp`:**
   - Start the dedicated `QThread` and `DatabaseWorker` unconditionally (not only under `--demo`) and bind it to `MainWindow` via `window.bindDatabaseWorker(&worker)`.
   - Keep `--demo` seeding an ephemeral encrypted vault and opening it automatically for quick testing.
   - Ensure clean shutdown in all modes: unbind worker, close any open database via `DatabaseWorker::closeDatabase(...)` with `Qt::BlockingQueuedConnection`, then `workerThread.quit()` and `workerThread.wait()`.
2. **Vault File Actions & `SingleInstanceLock` in `MainWindow` (`src/ui/MainWindow.h`, `src/ui/MainWindow_Session.cpp`, `src/ui/MainWindow_Worker.cpp`):**
   - Track the active database path (`m_activeDbPath`) and hold a `std::unique_ptr<SingleInstanceLock>` for the currently open `.db` file (NFR-15), releasing it when switching vaults or closing.
   - Add injectable test callbacks on `MainWindow`:
     - `OpenFileCallback` (defaults to `QFileDialog::getOpenFileName`)
     - `PasswordCallback` (defaults to modal `PasswordDialog` in `CreateVault` or `OpenVault` mode, returning `std::shared_ptr<SecureBuffer>`)
   - Wire `MainToolbar::newFileRequested()`, `openFileRequested()`, and `saveAsRequested()`:
     - **New File:** prompt for `.db` save path -> prompt for new password (`CreateVault`) -> flush pending edits & close any open vault -> acquire `SingleInstanceLock` -> call `DatabaseWorker::openDatabase(path, pass, trashRetentionDays)` -> on `databaseOpened(true, ...)`, reset tree model and create/focus initial state cleanly.
     - **Open File:** prompt for existing `.db` path -> acquire `SingleInstanceLock` (rejecting with error if locked by another instance) -> prompt for password (`OpenVault`) -> flush pending edits & close any open vault -> call `DatabaseWorker::openDatabase(path, pass, trashRetentionDays)` -> on `databaseOpened(true, ...)`, populate `NodeTreeModel` and select the first root node if present.
     - **Save As:** requires an open database; prompt for destination `.db` path -> flush pending edits (`SessionController::flushNow()`) -> export via `DatabaseWorker::exportDatabase(targetPath)` (WAL checkpoint + atomic copy).
   - Emit `vaultOpened(bool ok, const QString& dbPath, const QString& error)` signal so UI/tests can observe open/new outcomes without blocking.
   - Guard all hamburger-menu handlers so triggering them with no active vault/callback in offscreen tests (e.g., `test_main_layout`) never hangs on modal dialogs.
3. **Integration Tests (`tests/test_vault_lifecycle.cpp`, `tests/CMakeLists.txt`):**
   - Register `test_vault_lifecycle` in `tests/CMakeLists.txt` with `QT_QPA_PLATFORM=offscreen`.
   - Test **New File**: creates an encrypted `.db` via `MainToolbar::newFileAction()->trigger()`, allows creating a node and saving content.
   - Test **Save As**: triggers `saveAsAction()`, flushes dirty edits, produces an intact `.db` copy.
   - Test **Open File**: opens the created/saved `.db` via `openFileAction()` with the correct password and verifies nodes and content load into `NodeTreeModel` and `NoteEditor`; verifies wrong password fails cleanly without crashing or corrupting state.
   - Test **SingleInstanceLock**: holding an active `SingleInstanceLock` on a `.db` prevents `Open File` from opening the same vault simultaneously.

## Files Allowed to Create/Edit
- `src/main.cpp`
- `src/ui/MainWindow.h`
- `src/ui/MainWindow_Session.cpp`
- `src/ui/MainWindow_Worker.cpp`
- `tests/CMakeLists.txt`
- `tests/test_vault_lifecycle.cpp`

## Acceptance Criteria (Definition of Done)
- [ ] Running the app without `--demo` starts and binds `DatabaseWorker` cleanly so `New File` and `Open File` work out of the box.
- [ ] `New File`, `Open File`, and `Save As` hamburger-menu actions work end-to-end with `PasswordDialog`, `SingleInstanceLock` (NFR-15), and `SecureBuffer` hygiene (NFR-16).
- [ ] Previously exported `.db` files can be opened via `Open File` with their original password and display intact hierarchy/content.
- [ ] `tests/test_vault_lifecycle.cpp` and all existing tests (including `test_main_layout`) pass; build has 0 errors and 0 warnings.
