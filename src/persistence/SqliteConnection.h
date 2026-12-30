#pragma once

#include "utils/Types.h"

#include <QString>

#include <cstdint>

struct sqlite3;

namespace ste {

class SecureBuffer;

// RAII wrapper over sqlite3* (SQLCipher C API) — DatabaseWorker thread only.
class SqliteConnection {
public:
    SqliteConnection() = default;
    ~SqliteConnection(); // sqlite3_close_v2

    SqliteConnection(const SqliteConnection&) = delete;
    SqliteConnection& operator=(const SqliteConnection&) = delete;

    Result<bool> open(const QString& dbPath, SecureBuffer& passphrase);
    Result<bool> openUnencrypted(const QString& dbPath);
    void close() noexcept;
    bool isOpen() const noexcept;
    bool isEncrypted() const noexcept;
    static bool isEncryptedDatabaseFile(const QString& dbPath);
    Result<bool> rekey(SecureBuffer& newPassphrase);
    Result<bool> runQuickCheck();
    Result<bool> runIntegrityCheck();
    Result<bool> checkpointTruncate();
    void releaseMemory() noexcept;                // sqlite3_db_release_memory
    std::int64_t cacheUsedBytes() const noexcept; // SQLITE_DBSTATUS_CACHE_USED
    sqlite3* raw() const noexcept;

private:
    Result<bool> validateOpenAndApplyPragmas();
    Result<bool> execSimple(const char* sql);
    Result<bool> runPragmaCheck(const char* pragmaSql, const char* checkName);

    sqlite3* m_db = nullptr;
    bool m_isEncrypted = false;
};

} // namespace ste
