#pragma once

#include "persistence/SqlCipherHeader.h"
#include "persistence/SqliteConnection.h"
#include "utils/Types.h"

#include <QByteArray>
#include <QDateTime>
#include <QString>

#include <cstdint>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

namespace ste::detail {

inline QString makeSqliteError(sqlite3* db, const char* context) {
    const QString prefix = QString::fromUtf8(context);
    if (db == nullptr) {
        return prefix + QStringLiteral(": database connection is null");
    }
    const char* msg = sqlite3_errmsg(db);
    if (msg == nullptr || msg[0] == '\0') {
        return prefix;
    }
    return prefix + QStringLiteral(": ") + QString::fromUtf8(msg);
}

inline sqlite3* requireOpenDb(SqliteConnection& conn, QString& error) {
    if (!conn.isOpen() || conn.raw() == nullptr) {
        error = QStringLiteral("Database connection is not open");
        return nullptr;
    }
    return conn.raw();
}

inline std::int64_t currentUtcSeconds() {
    return QDateTime::currentSecsSinceEpoch();
}

inline Result<bool> execSql(sqlite3* db, const char* sql, const char* context) {
    char* rawErr = nullptr;
    const int rc = sqlite3_exec(db, sql, nullptr, nullptr, &rawErr);
    if (rc != SQLITE_OK) {
        QString err = QString::fromUtf8(context);
        if (rawErr != nullptr && rawErr[0] != '\0') {
            err += QStringLiteral(": ") + QString::fromUtf8(rawErr);
        }
        sqlite3_free(rawErr);
        return {std::nullopt, err};
    }
    return {true, {}};
}

class SqliteStmt {
public:
    SqliteStmt() = default;
    explicit SqliteStmt(sqlite3_stmt* stmt) noexcept : m_stmt(stmt) {}

    ~SqliteStmt() {
        if (m_stmt != nullptr) {
            sqlite3_finalize(m_stmt);
        }
    }

    SqliteStmt(const SqliteStmt&) = delete;
    SqliteStmt& operator=(const SqliteStmt&) = delete;

    SqliteStmt(SqliteStmt&& other) noexcept : m_stmt(std::exchange(other.m_stmt, nullptr)) {}

    SqliteStmt& operator=(SqliteStmt&& other) noexcept {
        if (this != &other) {
            if (m_stmt != nullptr) {
                sqlite3_finalize(m_stmt);
            }
            m_stmt = std::exchange(other.m_stmt, nullptr);
        }
        return *this;
    }

    static Result<SqliteStmt> prepare(sqlite3* db, const char* sql, const char* context) {
        sqlite3_stmt* raw = nullptr;
        const int rc = sqlite3_prepare_v2(db, sql, -1, &raw, nullptr);
        if (rc != SQLITE_OK) {
            if (raw != nullptr) {
                sqlite3_finalize(raw);
            }
            return {std::nullopt, makeSqliteError(db, context)};
        }
        return {SqliteStmt(raw), {}};
    }

    int step() noexcept { return sqlite3_step(m_stmt); }

    int reset() noexcept {
        sqlite3_clear_bindings(m_stmt);
        return sqlite3_reset(m_stmt);
    }

    bool bindInt64(int index, std::int64_t value) noexcept {
        return sqlite3_bind_int64(m_stmt, index, static_cast<sqlite3_int64>(value)) == SQLITE_OK;
    }

    bool bindInt(int index, int value) noexcept {
        return sqlite3_bind_int(m_stmt, index, value) == SQLITE_OK;
    }

    bool bindNull(int index) noexcept { return sqlite3_bind_null(m_stmt, index) == SQLITE_OK; }

    bool bindOptionalInt64(int index, std::optional<std::int64_t> value) noexcept {
        return value.has_value() ? bindInt64(index, *value) : bindNull(index);
    }

    bool bindText(int index, const QString& value) {
        const QByteArray utf8 = value.toUtf8();
        if (utf8.size() > std::numeric_limits<int>::max()) {
            return false;
        }
        const char* data = utf8.isEmpty() ? "" : utf8.constData();
        return sqlite3_bind_text(m_stmt, index, data, static_cast<int>(utf8.size()),
                                 SQLITE_TRANSIENT) == SQLITE_OK;
    }

    bool bindBlob(int index, const QByteArray& value) noexcept {
        if (value.size() > std::numeric_limits<int>::max()) {
            return false;
        }
        const void* data = value.isEmpty() ? static_cast<const void*>("")
                                           : static_cast<const void*>(value.constData());
        return sqlite3_bind_blob(m_stmt, index, data, static_cast<int>(value.size()),
                                 SQLITE_TRANSIENT) == SQLITE_OK;
    }

    bool columnIsNull(int col) const noexcept {
        return sqlite3_column_type(m_stmt, col) == SQLITE_NULL;
    }

    std::int64_t columnInt64(int col) const noexcept {
        return static_cast<std::int64_t>(sqlite3_column_int64(m_stmt, col));
    }

    int columnInt(int col) const noexcept { return sqlite3_column_int(m_stmt, col); }

    QString columnText(int col) const {
        const unsigned char* text = sqlite3_column_text(m_stmt, col);
        const int bytes = sqlite3_column_bytes(m_stmt, col);
        if (text == nullptr || bytes <= 0) {
            return {};
        }
        return QString::fromUtf8(reinterpret_cast<const char*>(text), bytes);
    }

    QByteArray columnBlob(int col) const {
        const void* data = sqlite3_column_blob(m_stmt, col);
        const int bytes = sqlite3_column_bytes(m_stmt, col);
        if (data == nullptr || bytes <= 0) {
            return {};
        }
        return QByteArray(reinterpret_cast<const char*>(data), bytes);
    }

private:
    sqlite3_stmt* m_stmt = nullptr;
};

class Transaction {
public:
    explicit Transaction(sqlite3* db) noexcept : m_db(db) {}

    ~Transaction() {
        if (m_active && m_db != nullptr) {
            sqlite3_exec(m_db, "ROLLBACK;", nullptr, nullptr, nullptr);
        }
    }

    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;

    Result<bool> begin() {
        auto res = execSql(m_db, "BEGIN IMMEDIATE;", "Failed to begin transaction");
        if (res.ok()) {
            m_active = true;
        }
        return res;
    }

    Result<bool> commit() {
        if (!m_active) {
            return {false, QStringLiteral("No active transaction to commit")};
        }
        auto res = execSql(m_db, "COMMIT;", "Failed to commit transaction");
        if (res.ok()) {
            m_active = false;
        }
        return res;
    }

private:
    sqlite3* m_db = nullptr;
    bool m_active = false;
};

inline Result<NodeMeta> fetchNodeMeta(sqlite3* db, NodeId id) {
    auto stmtRes = SqliteStmt::prepare(
        db,
        "SELECT id, parent_id, sort_order, title, is_deleted, deleted_at FROM nodes WHERE id = ?;",
        "Failed to prepare node lookup");
    if (!stmtRes.ok()) {
        return {std::nullopt, stmtRes.error};
    }

    SqliteStmt& stmt = *stmtRes.value;
    if (!stmt.bindInt64(1, id)) {
        return {std::nullopt, makeSqliteError(db, "Failed to bind node id")};
    }

    const int rc = stmt.step();
    if (rc == SQLITE_DONE) {
        return {std::nullopt, QStringLiteral("Node not found")};
    }
    if (rc != SQLITE_ROW) {
        return {std::nullopt, makeSqliteError(db, "Failed to fetch node")};
    }

    NodeMeta meta;
    meta.id = stmt.columnInt64(0);
    if (!stmt.columnIsNull(1)) {
        meta.parentId = stmt.columnInt64(1);
    }
    meta.sortOrder = stmt.columnInt(2);
    meta.title = stmt.columnText(3);
    meta.isDeleted = stmt.columnInt(4) != 0;
    meta.deletedAt = stmt.columnIsNull(5) ? 0 : stmt.columnInt64(5);
    return {std::move(meta), {}};
}

inline Result<std::vector<NodeMeta>> loadNodesByDeletedFlag(sqlite3* db, bool deleted) {
    const char* sql = deleted ? "SELECT id, parent_id, sort_order, title, is_deleted, deleted_at "
                                "FROM nodes WHERE is_deleted = 1 "
                                "ORDER BY deleted_at DESC, parent_id ASC, sort_order ASC, id ASC;"
                              : "SELECT id, parent_id, sort_order, title, is_deleted, deleted_at "
                                "FROM nodes WHERE is_deleted = 0 "
                                "ORDER BY parent_id ASC, sort_order ASC, id ASC;";

    auto stmtRes = SqliteStmt::prepare(db, sql, "Failed to prepare node list query");
    if (!stmtRes.ok()) {
        return {std::nullopt, stmtRes.error};
    }

    SqliteStmt& stmt = *stmtRes.value;
    std::vector<NodeMeta> nodes;
    int rc = SQLITE_OK;
    while ((rc = stmt.step()) == SQLITE_ROW) {
        NodeMeta meta;
        meta.id = stmt.columnInt64(0);
        if (!stmt.columnIsNull(1)) {
            meta.parentId = stmt.columnInt64(1);
        }
        meta.sortOrder = stmt.columnInt(2);
        meta.title = stmt.columnText(3);
        meta.isDeleted = stmt.columnInt(4) != 0;
        meta.deletedAt = stmt.columnIsNull(5) ? 0 : stmt.columnInt64(5);
        nodes.push_back(std::move(meta));
    }

    if (rc != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to read node list")};
    }
    return {std::move(nodes), {}};
}

inline Result<bool> cleanupOrphanImages(sqlite3* db) {
    return execSql(db,
                   "DELETE FROM node_images "
                   "WHERE id NOT IN (SELECT DISTINCT image_id FROM node_image_refs);",
                   "Failed to clean orphan images");
}

} // namespace ste::detail
