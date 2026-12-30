# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M4.3`
- **Title:** Implement `BackupService` (Online Backup API, up to 2 rotated copies, `.tmp` + atomic `rename()`, FR-26/NFR-19)

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/persistence/BackupService.h`, `src/persistence/DatabaseWorker.h`, `src/persistence/DatabaseWorker.cpp`, `src/persistence/SqliteConnection.h`
- **Header only (API contract — do NOT read `.cpp`):** `src/utils/Types.h`, `src/utils/SecureBuffer.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`FR-26`, `NFR-19`), `docs/living/DATA_MODEL.md` (`Automatic Backup Policy`), `docs/living/ARCHITECTURE.md` (`4.4 Safe Shutdown and Backups`), `CMakeLists.txt` (`STE_PERSISTENCE_SOURCES`), `tests/CMakeLists.txt` (test registration pattern)

## Scope and Deliverables
1. **`BackupService` Implementation (`src/persistence/BackupService.h`, `src/persistence/BackupService.cpp`, `CMakeLists.txt`):**
   - Implement `BackupService::createAtomicBackup(SqliteConnection& source, const QString& backupDir, const QString& baseName, int maxBackups)` using the SQLite Online Backup API (`sqlite3_backup_init` / `sqlite3_backup_step` / `sqlite3_backup_finish`) wrapped in RAII (zero raw `new`/`delete`, guaranteed `sqlite3_backup_finish` on all exit paths).
   - Clamp `maxBackups` to `0..2` (0 disables backup creation and returns success with an empty path; 1 keeps `<baseName>.bak1.db`; 2 rotates `<baseName>.bak1.db` -> `<baseName>.bak2.db` and promotes new backup to `<baseName>.bak1.db`).
   - Open the encrypted destination database (`<backupDir>/<baseName>.bak1.db.tmp`) using SQLCipher with the same passphrase/key or SQLCipher-compatible online backup target (verify via SQLCipher `sqlite3_backup_init` semantics on encrypted DBs — if SQLCipher requires setting the destination key or `VACUUM INTO` / key transfer, verify and ensure the resulting `.bak1.db` is encrypted and readable with the same passphrase, never plaintext!).
   - Flush and `fsync()` the temporary `.tmp` file (and parent directory where applicable) before performing atomic POSIX `rename()` so a mid-backup failure never destroys an existing `.bak1.db` or `.bak2.db`. Clean up any stale `.tmp` file on failure.
   - Register `src/persistence/BackupService.cpp` under `STE_PERSISTENCE_SOURCES` in `CMakeLists.txt`.
2. **`DatabaseWorker` Shutdown Backup Hook (`src/persistence/DatabaseWorker.h`, `src/persistence/DatabaseWorker.cpp`):**
   - Add an async `createBackup(const QString& backupDir, const QString& baseName, int maxBackups)` slot (and/or close-time backup hook with `PRAGMA quick_check` per Architecture §4.4) on `DatabaseWorker`, emitting `backupCompleted(bool ok, const QString& backupPath, const QString& error)`.
   - Ensure backup execution runs strictly on the Worker Thread (never blocking the UI Thread).
3. **Unit & Integration Tests (`tests/test_backup_service.cpp`, `tests/CMakeLists.txt`):**
   - Register `test_backup_service` in `tests/CMakeLists.txt`.
   - Test creating an encrypted WAL-mode database with nodes/content, running `BackupService::createAtomicBackup()` with `maxBackups = 2`:
     - Verify `.bak1.db` is created, no leftover `.tmp` file remains, and `.bak1.db` opens with the original passphrase and passes `PRAGMA quick_check` with intact data (and fails to open with a wrong passphrase, proving encryption is preserved).
     - Modify the source DB and run a second backup: verify rotation (`bak1` -> `bak2`, new data in `bak1`, older data preserved in `bak2`).
     - Run a third backup: verify cap at 2 copies (no `bak3` created).
     - Test `maxBackups = 0` (no files created) and invalid/unwritable backup directory error handling without destroying existing backups.
   - Test `DatabaseWorker::createBackup()` asynchronously via `QSignalSpy`.

## Files Allowed to Create/Edit
- `CMakeLists.txt`
- `src/persistence/BackupService.h`
- `src/persistence/BackupService.cpp`
- `src/persistence/DatabaseWorker.h`
- `src/persistence/DatabaseWorker.cpp`
- `tests/CMakeLists.txt`
- `tests/test_backup_service.cpp`

## Acceptance Criteria (Definition of Done)
- [ ] `BackupService::createAtomicBackup()` produces a consistent, encrypted SQLCipher copy from a live WAL-mode database via Online Backup API + `.tmp` + `fsync` + atomic `rename()` (FR-26, NFR-19).
- [ ] Rotation caps copies at `maxBackups` (up to 2: `*.bak1.db`, `*.bak2.db`) without leaving stale `.tmp` files or corrupting existing backups on failure.
- [ ] `DatabaseWorker::createBackup()` runs off the UI thread and reports status via `backupCompleted()`.
- [ ] `tests/test_backup_service.cpp` passes; build has 0 errors and 0 warnings; all tests pass.
