# ADR 0002: SQLCipher 4.x via Native C API (RAII) in a Worker Thread

* **Status:** Accepted
* **Date:** 2026-12-29
* **Related requirements:** FR-24, FR-25, NFR-02, NFR-07, NFR-08, NFR-16, NFR-19

## Context
The notebook stores sensitive notes and image BLOBs in a single locally encrypted file, requiring stutter-free auto-save every 1 minute and fast global search (FTS5) across thousands of notes.

## Decision
Use **SQLCipher 4.x** linked against **OpenSSL 3.x+ (`libcrypto`)** with 4 KB page-level encryption (AES-256-CBC + HMAC-SHA512 accelerated by AES-NI), accessed **exclusively through the native C API** wrapped in C++ RAII classes (`SqliteConnection`, `SqliteStatement`), running on a **dedicated Worker Thread** with a single connection kept open throughout the session in WAL mode.

## Alternatives Considered and Rejected
* **Whole-file encryption (e.g., `.ctx` / 7z):** forces re-encrypting and rewriting the entire file on every auto-save, causing stutters and high corruption risk on power loss.
* **`QtSql` driver (`QSqlDatabase` / `QSqlQuery`):** does not embed SQLCipher natively without rebuilding a plugin, adds extra memory copies via `QVariant` for image BLOBs, and hinders fine-grained control over prepared statements and backup/memory-release APIs (`sqlite3_backup_*`, `sqlite3_db_release_memory`).
* **SQLite3MultipleCiphers:** solid option without an OpenSSL dependency, but rejected in favor of SQLCipher for its AES-NI hardware acceleration via OpenSSL (better BLOB throughput), audited maturity, and direct compatibility with inspection tools during development.

## Consequences
* **Positive:** auto-save modifies only changed 4 KB pages; zero unnecessary BLOB copies; native FTS5 over an encrypted database; direct access to the Online Backup API and explicit key memory hygiene (`OPENSSL_cleanse` + `mlock`).
* **Negative:** requires explicit CMake linkage of `sqlcipher` and `OpenSSL::Crypto` and bundling those `.so` libraries in the portable release.
