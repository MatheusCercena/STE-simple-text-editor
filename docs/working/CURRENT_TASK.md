# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M1.2`
- **Title:** Implement `SqliteConnection` (RAII SQLCipher, Mandatory PRAGMAs, `rekey`, `quick_check`, `releaseMemory`) with Unit Tests

## Allowed Reading (Strict)
- **Docs:** `docs/living/CONVENTIONS.md`, `docs/living/ARCHITECTURE.md` (section 5.2), `docs/living/DATA_MODEL.md` (section 1), `docs/living/adr/0002-sqlcipher-native-c-api.md` *(search `docs/living/SPEC.md` only for `FR-24`, `NFR-07`, `NFR-16`, `NFR-17`, `NFR-19` if needed)*
- **Code:** `CMakeLists.txt`, `src/persistence/SqliteConnection.h`, `src/utils/SecureBuffer.h`, `src/utils/Types.h`, `tests/CMakeLists.txt`

## Scope and Deliverables
1. Implement `src/persistence/SqliteConnection.cpp` (and add private members/helpers to `src/persistence/SqliteConnection.h` as needed, preserving the public contract in `ARCHITECTURE.md` section 5.2):
   - Open encrypted SQLCipher database via `sqlite3_open_v2()` + `sqlite3_key()` using the `SecureBuffer` passphrase (reject empty passphrase/path; verify key validity by querying `sqlite_master` or `PRAGMA cipher_version` + `sqlite_master` so wrong passphrases fail immediately on `open()`).
   - Apply mandatory PRAGMAs immediately after key validation: `page_size = 4096`, `journal_mode = WAL`, `synchronous = NORMAL`, `foreign_keys = ON`, `secure_delete = ON`, `busy_timeout = 3000`.
   - Implement `close()` (via `sqlite3_close_v2()`), `isOpen()`, `raw()`, `rekey(SecureBuffer& newPassphrase)` (via `sqlite3_rekey()`), `runQuickCheck()` (`PRAGMA quick_check;`), `runIntegrityCheck()` (`PRAGMA integrity_check;`), `checkpointTruncate()` (`PRAGMA wal_checkpoint(TRUNCATE);`), and `releaseMemory()` (`sqlite3_db_release_memory()`).
   - Ensure RAII cleanup in `~SqliteConnection()` and on partial-open failures (never leak `sqlite3*`).
2. Add `src/persistence/SqliteConnection.h` and `src/persistence/SqliteConnection.cpp` to `STE_CORE_SOURCES` in `CMakeLists.txt`.
3. Add unit tests in `tests/test_sqlite_connection.cpp` (using `QTEST_GUILESS_MAIN` and `QTemporaryDir`) and register `test_sqlite_connection` in `tests/CMakeLists.txt`:
   - Create and open an encrypted database; verify mandatory PRAGMAs are active (`journal_mode == wal`, `foreign_keys == 1`, `secure_delete == 1`, `busy_timeout == 3000`, `page_size == 4096`).
   - Verify raw database file on disk does not contain plaintext table/data bytes (proving SQLCipher encryption is active).
   - Close and reopen with correct passphrase succeeds; reopen with wrong passphrase fails cleanly and leaves connection closed.
   - `rekey()` changes the passphrase: old passphrase fails, new passphrase opens and reads existing data.
   - `runQuickCheck()`, `runIntegrityCheck()`, `checkpointTruncate()`, and `releaseMemory()` succeed on an open connection and handle closed connections safely.

## Files Allowed to Create/Edit
- `src/persistence/SqliteConnection.h` *(private members/includes only if required)*
- `src/persistence/SqliteConnection.cpp`
- `CMakeLists.txt`
- `tests/CMakeLists.txt`
- `tests/test_sqlite_connection.cpp`

## Acceptance Criteria (Definition of Done)
- [ ] `SqliteConnection` opens/creates SQLCipher-encrypted databases via native C API (`sqlite3_key`), rejects wrong passphrases immediately, and applies all mandatory PRAGMAs.
- [ ] `rekey()`, `runQuickCheck()`, `runIntegrityCheck()`, `checkpointTruncate()`, `releaseMemory()`, and RAII `close()` work as specified without leaking `sqlite3*`.
- [ ] Build has 0 errors and 0 warnings; all tests pass (`test_smoke`, `test_secure_buffer`, `test_single_instance_lock`, `test_sqlite_connection`).
