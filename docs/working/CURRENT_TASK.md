# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M1.4`
- **Title:** Implement `DatabaseWorker` (`QThread` Producer-Consumer) and `PasswordDialog` (Create/Open Vault)

## Allowed Reading (Strict)
- **Docs:** `docs/living/CONVENTIONS.md`, `docs/living/ARCHITECTURE.md` (sections 3, 4.1, 4.3, 4.4, 5.2), `docs/living/DATA_MODEL.md` (sections 1, 3.3) *(search `docs/living/SPEC.md` only for `FR-12`, `FR-24`, `NFR-16`, `NFR-17`, `NFR-19` if needed)*
- **Code:** `CMakeLists.txt`, `src/persistence/DatabaseWorker.h`, `src/persistence/SqliteConnection.h`, `src/persistence/DatabaseRepository.h`, `src/utils/Types.h`, `src/utils/SecureBuffer.h`, `tests/CMakeLists.txt`

## Scope and Deliverables
1. Implement `src/persistence/DatabaseWorker.cpp` (and add private members/helpers in `src/persistence/DatabaseWorker.h` as needed, preserving the public contract in `ARCHITECTURE.md` section 5.2):
   - Register metatypes if required for queued signals/slots across `QThread` (`std::vector<NodeMeta>`, `NodeContent`, `EncodedImage`, `std::vector<ImageId>`, `std::vector<SearchHit>`, `std::shared_ptr<SecureBuffer>`).
   - `openDatabase(path, passphrase, trashRetentionDays)`: opens `SqliteConnection` with `passphrase` (wiping it afterward via `SecureBuffer::clear()`), initializes schema via `DatabaseRepository::initializeSchema()`, purges expired trash (per open decision on `trashRetentionDays`), loads active nodes, and emits `databaseOpened(ok, error, activeNodes)`.
   - `closeDatabase(createBackup, maxBackups, backupDir)`: runs `quick_check`, `checkpointTruncate()`, and closes the connection cleanly (note: `BackupService` wiring is deferred to `M4.3`; keep the slot signature stable).
   - `fetchNodeContent(id)`, `saveNodeContent(id, html, plainText, imageIds)` (saves content and calls `syncNodeImageRefs`), `storeImageAsync(nodeId, tempToken, img, dedup)`, `fetchImageBlob(imageId)`, `searchGlobal(query)`, and `releaseMemory()`.
   - Guard all operations against a closed connection, never letting exceptions cross Qt slots.
2. Implement `src/ui/PasswordDialog.h` and `src/ui/PasswordDialog.cpp`:
   - Modal `QDialog` supporting `Open` and `Create` vault modes (with confirmation field in `Create` mode).
   - Reads passphrase directly into a `std::shared_ptr<SecureBuffer>`, clears line edits immediately after acceptance/rejection, and applies the minimum password length decision from `HANDOFF.md`.
   - Dark pure-black (`#000000`) styling consistent with `MainWindow`.
3. Add `DatabaseWorker.h/.cpp` and `PasswordDialog.h/.cpp` to `STE_CORE_SOURCES` in `CMakeLists.txt`.
4. Add unit/widget tests and register them in `tests/CMakeLists.txt`:
   - `tests/test_database_worker.cpp`: exercises `DatabaseWorker` moved to a dedicated `QThread` with `QSignalSpy` (`openDatabase`, `saveNodeContent`, `fetchNodeContent`, `storeImageAsync`, `fetchImageBlob`, `searchGlobal`, `releaseMemory`, `closeDatabase`, wrong passphrase error, passphrase wiped after open).
   - `tests/test_password_dialog.cpp`: widget test (`QT_QPA_PLATFORM=offscreen` in CTest `ENVIRONMENT`) validating Open/Create modes, confirmation mismatch rejection, minimum password rule, and `SecureBuffer` retrieval + `QLineEdit` wipe.

## Files Allowed to Create/Edit
- `src/persistence/DatabaseWorker.h` *(private members/includes only if required)*
- `src/persistence/DatabaseWorker.cpp`
- `src/ui/PasswordDialog.h`
- `src/ui/PasswordDialog.cpp`
- `CMakeLists.txt`
- `tests/CMakeLists.txt`
- `tests/test_database_worker.cpp`
- `tests/test_password_dialog.cpp`

## Acceptance Criteria (Definition of Done)
- [ ] `DatabaseWorker` executes all SQLCipher operations strictly on its worker thread, emits queued signals accurately, wipes `SecureBuffer` after open, and closes cleanly.
- [ ] `PasswordDialog` supports Create and Open modes, validates inputs per the resolved decision, wipes `QLineEdit` contents, and returns the passphrase in `SecureBuffer`.
- [ ] `test_database_worker` runs headless (`QTEST_GUILESS_MAIN`) and `test_password_dialog` sets `QT_QPA_PLATFORM=offscreen` in CTest.
- [ ] Build has 0 errors and 0 warnings; all tests pass.
