#pragma once

#include "utils/Types.h"

#include <QString>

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
    void close() noexcept;
    bool isOpen() const noexcept;
    Result<bool> rekey(SecureBuffer& newPassphrase);
    Result<bool> runQuickCheck();
    Result<bool> runIntegrityCheck();
    Result<bool> checkpointTruncate();
    void releaseMemory() noexcept; // sqlite3_db_release_memory
    sqlite3* raw() const noexcept;

private:
    Result<bool> execSimple(const char* sql);
    Result<bool> runPragmaCheck(const char* pragmaSql, const char* checkName);

    sqlite3* m_db = nullptr;
};

} // namespace ste
