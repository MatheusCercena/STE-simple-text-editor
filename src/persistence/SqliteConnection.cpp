#include "persistence/SqliteConnection.h"

#include "persistence/SqlCipherHeader.h"
#include "utils/SecureBuffer.h"

#include <QByteArray>
#include <QFile>
#include <QLatin1StringView>
#include <QStringList>

#include <limits>
#include <memory>

namespace ste {

namespace {

struct StmtDeleter {
    void operator()(sqlite3_stmt* stmt) const noexcept {
        if (stmt != nullptr) {
            sqlite3_finalize(stmt);
        }
    }
};

struct SqliteFreeDeleter {
    void operator()(char* ptr) const noexcept {
        if (ptr != nullptr) {
            sqlite3_free(ptr);
        }
    }
};

using UniqueStmt = std::unique_ptr<sqlite3_stmt, StmtDeleter>;
using UniqueSqliteChar = std::unique_ptr<char, SqliteFreeDeleter>;

QString lastSqliteError(sqlite3* db, int fallbackRc) {
    if (db != nullptr) {
        const char* msg = sqlite3_errmsg(db);
        if (msg != nullptr && msg[0] != '\0') {
            return QString::fromUtf8(msg);
        }
    }
    const char* errStr = sqlite3_errstr(fallbackRc);
    return errStr != nullptr ? QString::fromUtf8(errStr) : QStringLiteral("Unknown SQLite error");
}

} // namespace

SqliteConnection::~SqliteConnection() {
    close();
}

Result<bool> SqliteConnection::open(const QString& dbPath, SecureBuffer& passphrase) {
    close();

    if (dbPath.trimmed().isEmpty()) {
        return {std::nullopt, QStringLiteral("Database path must not be empty.")};
    }

    const auto keyView = passphrase.view();
    if (keyView.empty()) {
        return {std::nullopt, QStringLiteral("Database passphrase must not be empty.")};
    }

    if (keyView.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        return {std::nullopt, QStringLiteral("Database passphrase exceeds maximum length.")};
    }

    const QByteArray pathUtf8 = dbPath.toUtf8();
    sqlite3* rawDb = nullptr;
    const int openRc = sqlite3_open_v2(pathUtf8.constData(), &rawDb,
                                       SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);

    m_db = rawDb;
    if (openRc != SQLITE_OK || m_db == nullptr) {
        const QString err = lastSqliteError(m_db, openRc);
        close();
        return {std::nullopt, QStringLiteral("Failed to open database: %1").arg(err)};
    }

    const int keyRc = sqlite3_key(m_db, keyView.data(), static_cast<int>(keyView.size()));
    passphrase.clear();
    if (keyRc != SQLITE_OK) {
        const QString err = lastSqliteError(m_db, keyRc);
        close();
        return {std::nullopt, QStringLiteral("Failed to apply SQLCipher key: %1").arg(err)};
    }

    // Verify SQLCipher codec is active.
    {
        sqlite3_stmt* rawStmt = nullptr;
        const int prepRc =
            sqlite3_prepare_v2(m_db, "PRAGMA cipher_version;", -1, &rawStmt, nullptr);
        UniqueStmt stmt(rawStmt);
        if (prepRc != SQLITE_OK || !stmt) {
            const QString err = lastSqliteError(m_db, prepRc);
            close();
            return {std::nullopt, QStringLiteral("Failed to verify SQLCipher codec: %1").arg(err)};
        }

        const int stepRc = sqlite3_step(stmt.get());
        const unsigned char* versionText =
            (stepRc == SQLITE_ROW) ? sqlite3_column_text(stmt.get(), 0) : nullptr;
        if (stepRc != SQLITE_ROW || versionText == nullptr || versionText[0] == '\0') {
            close();
            return {std::nullopt, QStringLiteral("SQLCipher codec is not active.")};
        }
    }

    auto res = validateOpenAndApplyPragmas();
    if (!res.ok()) {
        return res;
    }
    m_isEncrypted = true;
    return {true, {}};
}

Result<bool> SqliteConnection::openUnencrypted(const QString& dbPath) {
    close();

    if (dbPath.trimmed().isEmpty()) {
        return {std::nullopt, QStringLiteral("Database path must not be empty.")};
    }

    const QByteArray pathUtf8 = dbPath.toUtf8();
    sqlite3* rawDb = nullptr;
    const int openRc = sqlite3_open_v2(pathUtf8.constData(), &rawDb,
                                       SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);

    m_db = rawDb;
    if (openRc != SQLITE_OK || m_db == nullptr) {
        const QString err = lastSqliteError(m_db, openRc);
        close();
        return {std::nullopt, QStringLiteral("Failed to open database: %1").arg(err)};
    }

    auto res = validateOpenAndApplyPragmas();
    if (!res.ok()) {
        return res;
    }
    m_isEncrypted = false;
    return {true, {}};
}

Result<bool> SqliteConnection::validateOpenAndApplyPragmas() {
    // Force immediate validation against page 1 (fails with SQLITE_NOTADB on wrong key or
    // attempting to open an encrypted database without a key).
    {
        sqlite3_stmt* rawStmt = nullptr;
        const int prepRc =
            sqlite3_prepare_v2(m_db, "SELECT count(*) FROM sqlite_master;", -1, &rawStmt, nullptr);
        UniqueStmt stmt(rawStmt);
        if (prepRc != SQLITE_OK || !stmt) {
            const QString err = lastSqliteError(m_db, prepRc);
            close();
            return {std::nullopt,
                    QStringLiteral(
                        "Failed to unlock database (invalid passphrase or corrupted file): %1")
                        .arg(err)};
        }

        const int stepRc = sqlite3_step(stmt.get());
        if (stepRc != SQLITE_ROW) {
            const QString err = lastSqliteError(m_db, stepRc);
            close();
            return {std::nullopt,
                    QStringLiteral(
                        "Failed to unlock database (invalid passphrase or corrupted file): %1")
                        .arg(err)};
        }
    }

    // Apply mandatory PRAGMAs immediately after validation (DATA_MODEL.md section 1).
    // Cap page cache to 1 MiB (-1024 KiB) to bound resident SQLCipher pager heap.
    constexpr const char* kMandatoryPragmas[] = {
        "PRAGMA page_size = 4096;",   "PRAGMA journal_mode = WAL;", "PRAGMA synchronous = NORMAL;",
        "PRAGMA foreign_keys = ON;",  "PRAGMA secure_delete = ON;", "PRAGMA busy_timeout = 3000;",
        "PRAGMA cache_size = -1024;",
    };

    for (const char* pragmaSql : kMandatoryPragmas) {
        auto pragmaRes = execSimple(pragmaSql);
        if (!pragmaRes.ok()) {
            close();
            return {std::nullopt, QStringLiteral("Failed to apply mandatory PRAGMA (%1): %2")
                                      .arg(QString::fromUtf8(pragmaSql), pragmaRes.error)};
        }
    }

    return {true, {}};
}

void SqliteConnection::close() noexcept {
    if (m_db != nullptr) {
        sqlite3_close_v2(m_db);
        m_db = nullptr;
    }
    m_isEncrypted = false;
}

bool SqliteConnection::isOpen() const noexcept {
    return m_db != nullptr;
}

bool SqliteConnection::isEncrypted() const noexcept {
    return m_db != nullptr && m_isEncrypted;
}

bool SqliteConnection::isEncryptedDatabaseFile(const QString& dbPath) {
    QFile file(dbPath);
    if (!file.exists() || file.size() < 16) {
        return false;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray header = file.read(16);
    static const QByteArray kSqliteMagic("SQLite format 3\0", 16);
    return header.size() == 16 && header != kSqliteMagic;
}

Result<bool> SqliteConnection::rekey(SecureBuffer& newPassphrase) {
    if (!isOpen()) {
        return {std::nullopt, QStringLiteral("Cannot rekey: database connection is not open.")};
    }

    const auto keyView = newPassphrase.view();
    if (keyView.empty()) {
        return {std::nullopt, QStringLiteral("New passphrase must not be empty.")};
    }

    if (keyView.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        return {std::nullopt, QStringLiteral("New passphrase exceeds maximum length.")};
    }

    const int rc = sqlite3_rekey(m_db, keyView.data(), static_cast<int>(keyView.size()));
    newPassphrase.clear();
    if (rc != SQLITE_OK) {
        return {std::nullopt,
                QStringLiteral("Failed to rekey database: %1").arg(lastSqliteError(m_db, rc))};
    }

    return {true, {}};
}

Result<bool> SqliteConnection::runQuickCheck() {
    return runPragmaCheck("PRAGMA quick_check;", "quick_check");
}

Result<bool> SqliteConnection::runIntegrityCheck() {
    return runPragmaCheck("PRAGMA integrity_check;", "integrity_check");
}

Result<bool> SqliteConnection::checkpointTruncate() {
    if (!isOpen()) {
        return {std::nullopt,
                QStringLiteral("Cannot checkpoint WAL: database connection is not open.")};
    }

    sqlite3_stmt* rawStmt = nullptr;
    const int prepRc =
        sqlite3_prepare_v2(m_db, "PRAGMA wal_checkpoint(TRUNCATE);", -1, &rawStmt, nullptr);
    UniqueStmt stmt(rawStmt);
    if (prepRc != SQLITE_OK || !stmt) {
        return {std::nullopt, QStringLiteral("Failed to prepare WAL checkpoint: %1")
                                  .arg(lastSqliteError(m_db, prepRc))};
    }

    const int stepRc = sqlite3_step(stmt.get());
    if (stepRc != SQLITE_ROW) {
        return {std::nullopt, QStringLiteral("Failed to execute WAL checkpoint: %1")
                                  .arg(lastSqliteError(m_db, stepRc))};
    }

    const int busy = sqlite3_column_int(stmt.get(), 0);
    if (busy != 0) {
        return {std::nullopt,
                QStringLiteral("WAL checkpoint was blocked by another reader/writer.")};
    }

    return {true, {}};
}

void SqliteConnection::releaseMemory() noexcept {
    if (m_db != nullptr) {
        sqlite3_db_release_memory(m_db);
    }
}

std::int64_t SqliteConnection::cacheUsedBytes() const noexcept {
    if (m_db == nullptr) {
        return 0;
    }
    int current = 0;
    int highwater = 0;
    if (sqlite3_db_status(m_db, SQLITE_DBSTATUS_CACHE_USED, &current, &highwater, 0) != SQLITE_OK) {
        return 0;
    }
    return static_cast<std::int64_t>(current);
}

sqlite3* SqliteConnection::raw() const noexcept {
    return m_db;
}

Result<bool> SqliteConnection::execSimple(const char* sql) {
    if (!isOpen()) {
        return {std::nullopt, QStringLiteral("Database connection is not open.")};
    }

    char* rawErr = nullptr;
    const int rc = sqlite3_exec(m_db, sql, nullptr, nullptr, &rawErr);
    UniqueSqliteChar errGuard(rawErr);
    if (rc != SQLITE_OK) {
        const QString err =
            errGuard ? QString::fromUtf8(errGuard.get()) : lastSqliteError(m_db, rc);
        return {std::nullopt, err};
    }

    return {true, {}};
}

Result<bool> SqliteConnection::runPragmaCheck(const char* pragmaSql, const char* checkName) {
    if (!isOpen()) {
        return {std::nullopt, QStringLiteral("Cannot run %1: database connection is not open.")
                                  .arg(QLatin1StringView(checkName))};
    }

    sqlite3_stmt* rawStmt = nullptr;
    const int prepRc = sqlite3_prepare_v2(m_db, pragmaSql, -1, &rawStmt, nullptr);
    UniqueStmt stmt(rawStmt);
    if (prepRc != SQLITE_OK || !stmt) {
        return {std::nullopt,
                QStringLiteral("Failed to prepare %1: %2")
                    .arg(QLatin1StringView(checkName), lastSqliteError(m_db, prepRc))};
    }

    QStringList issues;
    int rowCount = 0;
    while (true) {
        const int stepRc = sqlite3_step(stmt.get());
        if (stepRc == SQLITE_ROW) {
            ++rowCount;
            const unsigned char* text = sqlite3_column_text(stmt.get(), 0);
            const QString value = text != nullptr
                                      ? QString::fromUtf8(reinterpret_cast<const char*>(text))
                                      : QString();
            if (rowCount == 1 && value.compare(QStringLiteral("ok"), Qt::CaseInsensitive) == 0) {
                continue;
            }
            issues.append(value);
        } else if (stepRc == SQLITE_DONE) {
            break;
        } else {
            return {std::nullopt,
                    QStringLiteral("Failed to execute %1: %2")
                        .arg(QLatin1StringView(checkName), lastSqliteError(m_db, stepRc))};
        }
    }

    if (rowCount == 0) {
        return {std::nullopt,
                QStringLiteral("%1 returned no result.").arg(QLatin1StringView(checkName))};
    }

    if (!issues.isEmpty() || rowCount != 1) {
        return {std::nullopt,
                QStringLiteral("%1 reported errors: %2")
                    .arg(QLatin1StringView(checkName), issues.join(QStringLiteral("; ")))};
    }

    return {true, {}};
}

} // namespace ste
