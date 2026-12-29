#include "persistence/DatabaseRepository.h"

#include "persistence/SqliteConnection.h"

#include <QDateTime>
#include <QStringList>
#include <queue>

#include <sqlite3.h>

#include <cstdint>
#include <limits>
#include <unordered_map>
#include <utility>

namespace ste {

namespace {

constexpr std::int64_t kSecondsPerDay = 86400;

QString makeSqliteError(sqlite3* db, const char* context) {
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

sqlite3* requireOpenDb(SqliteConnection& conn, QString& error) {
    if (!conn.isOpen() || conn.raw() == nullptr) {
        error = QStringLiteral("Database connection is not open");
        return nullptr;
    }
    return conn.raw();
}

std::int64_t currentUtcSeconds() {
    return QDateTime::currentSecsSinceEpoch();
}

Result<bool> execSql(sqlite3* db, const char* sql, const char* context) {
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

Result<NodeMeta> fetchNodeMeta(sqlite3* db, NodeId id) {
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

Result<std::vector<NodeMeta>> loadNodesByDeletedFlag(sqlite3* db, bool deleted) {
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

Result<bool> deleteFtsRow(sqlite3* db, NodeId id) {
    auto stmtRes = SqliteStmt::prepare(db, "DELETE FROM nodes_fts WHERE rowid = ?;",
                                       "Failed to prepare FTS delete");
    if (!stmtRes.ok()) {
        return {std::nullopt, stmtRes.error};
    }
    SqliteStmt& stmt = *stmtRes.value;
    if (!stmt.bindInt64(1, id)) {
        return {std::nullopt, makeSqliteError(db, "Failed to bind FTS delete rowid")};
    }
    if (stmt.step() != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to delete FTS row")};
    }
    return {true, {}};
}

Result<bool> insertFtsRow(sqlite3* db, NodeId id, const QString& title, const QString& plainText) {
    auto stmtRes = SqliteStmt::prepare(
        db, "INSERT INTO nodes_fts (rowid, title, content_plain) VALUES (?, ?, ?);",
        "Failed to prepare FTS insert");
    if (!stmtRes.ok()) {
        return {std::nullopt, stmtRes.error};
    }
    SqliteStmt& stmt = *stmtRes.value;
    if (!stmt.bindInt64(1, id) || !stmt.bindText(2, title) || !stmt.bindText(3, plainText)) {
        return {std::nullopt, makeSqliteError(db, "Failed to bind FTS insert values")};
    }
    if (stmt.step() != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to insert FTS row")};
    }
    return {true, {}};
}

Result<bool> cleanupOrphanImages(sqlite3* db) {
    return execSql(db,
                   "DELETE FROM node_images "
                   "WHERE id NOT IN (SELECT DISTINCT image_id FROM node_image_refs);",
                   "Failed to clean orphan images");
}

Result<bool> isSelfOrDescendant(sqlite3* db, NodeId ancestorId, NodeId candidateId) {
    if (ancestorId == candidateId) {
        return {true, {}};
    }

    auto stmtRes = SqliteStmt::prepare(db,
                                       "WITH RECURSIVE descendants(id) AS ("
                                       "  SELECT id FROM nodes WHERE id = ?"
                                       "  UNION ALL"
                                       "  SELECT n.id FROM nodes n "
                                       "  JOIN descendants d ON n.parent_id = d.id"
                                       ") "
                                       "SELECT 1 FROM descendants WHERE id = ? LIMIT 1;",
                                       "Failed to prepare cycle check query");
    if (!stmtRes.ok()) {
        return {std::nullopt, stmtRes.error};
    }

    SqliteStmt& stmt = *stmtRes.value;
    if (!stmt.bindInt64(1, ancestorId) || !stmt.bindInt64(2, candidateId)) {
        return {std::nullopt, makeSqliteError(db, "Failed to bind cycle check parameters")};
    }

    const int rc = stmt.step();
    if (rc == SQLITE_ROW) {
        return {true, {}};
    }
    if (rc == SQLITE_DONE) {
        return {false, {}};
    }
    return {std::nullopt, makeSqliteError(db, "Failed to execute cycle check")};
}

QString sanitizeFtsQuery(const QString& rawQuery) {
    const QString trimmed = rawQuery.trimmed();
    if (trimmed.isEmpty()) {
        return {};
    }

    const QStringList terms = trimmed.split(QChar::Space, Qt::SkipEmptyParts);
    QStringList quoted;
    quoted.reserve(terms.size());
    for (const QString& rawTerm : terms) {
        QString term;
        for (const QChar ch : rawTerm) {
            if (!ch.isSpace()) {
                if (ch == QLatin1Char('"')) {
                    term += QStringLiteral("\"\"");
                } else {
                    term += ch;
                }
            }
        }
        if (!term.isEmpty()) {
            quoted.push_back(QLatin1Char('"') + term + QLatin1Char('"'));
        }
    }
    return quoted.join(QLatin1Char(' '));
}

} // namespace

DatabaseRepository::DatabaseRepository(SqliteConnection& conn) : m_conn(conn) {
}

Result<bool> DatabaseRepository::initializeSchema() {
    QString err;
    sqlite3* db = requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    Transaction tx(db);
    if (auto res = tx.begin(); !res.ok()) {
        return res;
    }

    static constexpr const char* kSchemaSql = R"SQL(
        CREATE TABLE IF NOT EXISTS nodes (
            id          INTEGER PRIMARY KEY AUTOINCREMENT,
            parent_id   INTEGER NULL REFERENCES nodes(id) ON DELETE CASCADE,
            sort_order  INTEGER NOT NULL DEFAULT 0,
            title       TEXT    NOT NULL,
            is_deleted  INTEGER NOT NULL DEFAULT 0 CHECK (is_deleted IN (0, 1)),
            deleted_at  INTEGER NULL,
            created_at  INTEGER NOT NULL,
            updated_at  INTEGER NOT NULL
        );

        CREATE INDEX IF NOT EXISTS idx_nodes_parent_order
            ON nodes(parent_id, sort_order)
            WHERE is_deleted = 0;

        CREATE INDEX IF NOT EXISTS idx_nodes_trash
            ON nodes(is_deleted, deleted_at)
            WHERE is_deleted = 1;

        CREATE TABLE IF NOT EXISTS node_contents (
            node_id       INTEGER PRIMARY KEY REFERENCES nodes(id) ON DELETE CASCADE,
            content_html  TEXT NOT NULL DEFAULT '',
            content_plain TEXT NOT NULL DEFAULT ''
        );

        CREATE TABLE IF NOT EXISTS node_images (
            id          INTEGER PRIMARY KEY AUTOINCREMENT,
            sha256_hash BLOB    NULL,
            webp_blob   BLOB    NOT NULL,
            width       INTEGER NOT NULL CHECK (width > 0),
            height      INTEGER NOT NULL CHECK (height > 0),
            byte_size   INTEGER NOT NULL CHECK (byte_size > 0),
            created_at  INTEGER NOT NULL
        );

        CREATE INDEX IF NOT EXISTS idx_node_images_hash
            ON node_images(sha256_hash)
            WHERE sha256_hash IS NOT NULL;

        CREATE TABLE IF NOT EXISTS node_image_refs (
            node_id   INTEGER NOT NULL REFERENCES nodes(id) ON DELETE CASCADE,
            image_id  INTEGER NOT NULL REFERENCES node_images(id) ON DELETE CASCADE,
            PRIMARY KEY (node_id, image_id)
        );

        CREATE INDEX IF NOT EXISTS idx_node_image_refs_image
            ON node_image_refs(image_id);

        CREATE VIRTUAL TABLE IF NOT EXISTS nodes_fts USING fts5(
            title,
            content_plain,
            tokenize = 'unicode61 remove_diacritics 2'
        );

        CREATE TABLE IF NOT EXISTS vault_meta (
            key   TEXT PRIMARY KEY,
            value TEXT NOT NULL
        );
    )SQL";

    if (auto res = execSql(db, kSchemaSql, "Failed to initialize schema"); !res.ok()) {
        return res;
    }

    auto versionStmtRes =
        SqliteStmt::prepare(db, "PRAGMA user_version;", "Failed to read user_version");
    if (!versionStmtRes.ok()) {
        return {std::nullopt, versionStmtRes.error};
    }

    int currentVersion = 0;
    const int stepRc = versionStmtRes.value->step();
    if (stepRc == SQLITE_ROW) {
        currentVersion = versionStmtRes.value->columnInt(0);
    } else if (stepRc != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to step user_version query")};
    }

    if (currentVersion == 0) {
        if (auto res = execSql(db, "PRAGMA user_version = 1;", "Failed to set user_version");
            !res.ok()) {
            return res;
        }
    }

    return tx.commit();
}

Result<std::vector<NodeMeta>> DatabaseRepository::loadAllActiveNodes() {
    QString err;
    sqlite3* db = requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }
    return loadNodesByDeletedFlag(db, false);
}

Result<std::vector<NodeMeta>> DatabaseRepository::loadTrashNodes() {
    QString err;
    sqlite3* db = requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }
    return loadNodesByDeletedFlag(db, true);
}

Result<NodeContent> DatabaseRepository::loadNodeContent(NodeId id) {
    QString err;
    sqlite3* db = requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    auto stmtRes = SqliteStmt::prepare(
        db, "SELECT node_id, content_html, content_plain FROM node_contents WHERE node_id = ?;",
        "Failed to prepare node content lookup");
    if (!stmtRes.ok()) {
        return {std::nullopt, stmtRes.error};
    }

    SqliteStmt& stmt = *stmtRes.value;
    if (!stmt.bindInt64(1, id)) {
        return {std::nullopt, makeSqliteError(db, "Failed to bind node id")};
    }

    const int rc = stmt.step();
    if (rc == SQLITE_DONE) {
        return {std::nullopt, QStringLiteral("Node content not found")};
    }
    if (rc != SQLITE_ROW) {
        return {std::nullopt, makeSqliteError(db, "Failed to load node content")};
    }

    NodeContent content;
    content.nodeId = stmt.columnInt64(0);
    content.html = stmt.columnText(1);
    content.plainText = stmt.columnText(2);
    return {std::move(content), {}};
}

Result<NodeId> DatabaseRepository::createNode(std::optional<NodeId> parentId, int sortOrder,
                                              const QString& title) {
    QString err;
    sqlite3* db = requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    Transaction tx(db);
    if (auto res = tx.begin(); !res.ok()) {
        return {std::nullopt, res.error};
    }

    if (parentId.has_value()) {
        auto parentRes = fetchNodeMeta(db, *parentId);
        if (!parentRes.ok()) {
            return {std::nullopt, QStringLiteral("Parent node not found")};
        }
        if (parentRes.value->isDeleted) {
            return {std::nullopt, QStringLiteral("Cannot create node under a trashed parent")};
        }
    }

    const std::int64_t now = currentUtcSeconds();
    auto insertNodeRes = SqliteStmt::prepare(
        db,
        "INSERT INTO nodes (parent_id, sort_order, title, is_deleted, deleted_at, created_at, "
        "updated_at) VALUES (?, ?, ?, 0, NULL, ?, ?);",
        "Failed to prepare node insert");
    if (!insertNodeRes.ok()) {
        return {std::nullopt, insertNodeRes.error};
    }

    SqliteStmt& insertNode = *insertNodeRes.value;
    if (!insertNode.bindOptionalInt64(1, parentId) || !insertNode.bindInt(2, sortOrder) ||
        !insertNode.bindText(3, title) || !insertNode.bindInt64(4, now) ||
        !insertNode.bindInt64(5, now)) {
        return {std::nullopt, makeSqliteError(db, "Failed to bind node insert parameters")};
    }
    if (insertNode.step() != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to insert node")};
    }

    const NodeId newId = static_cast<NodeId>(sqlite3_last_insert_rowid(db));

    auto insertContentRes = SqliteStmt::prepare(
        db, "INSERT INTO node_contents (node_id, content_html, content_plain) VALUES (?, '', '');",
        "Failed to prepare node content insert");
    if (!insertContentRes.ok()) {
        return {std::nullopt, insertContentRes.error};
    }
    if (!insertContentRes.value->bindInt64(1, newId) ||
        insertContentRes.value->step() != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to insert initial node content")};
    }

    if (auto res = insertFtsRow(db, newId, title, {}); !res.ok()) {
        return {std::nullopt, res.error};
    }

    if (auto res = tx.commit(); !res.ok()) {
        return {std::nullopt, res.error};
    }
    return {newId, {}};
}

Result<bool> DatabaseRepository::saveNodeContent(NodeId id, const QString& html,
                                                 const QString& plainText) {
    QString err;
    sqlite3* db = requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    Transaction tx(db);
    if (auto res = tx.begin(); !res.ok()) {
        return res;
    }

    auto metaRes = fetchNodeMeta(db, id);
    if (!metaRes.ok()) {
        return {std::nullopt, metaRes.error};
    }

    auto updateNodeRes = SqliteStmt::prepare(db, "UPDATE nodes SET updated_at = ? WHERE id = ?;",
                                             "Failed to prepare node timestamp update");
    if (!updateNodeRes.ok()) {
        return {std::nullopt, updateNodeRes.error};
    }
    if (!updateNodeRes.value->bindInt64(1, currentUtcSeconds()) ||
        !updateNodeRes.value->bindInt64(2, id) || updateNodeRes.value->step() != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to update node timestamp")};
    }

    auto upsertRes =
        SqliteStmt::prepare(db,
                            "INSERT INTO node_contents (node_id, content_html, content_plain) "
                            "VALUES (?, ?, ?) "
                            "ON CONFLICT(node_id) DO UPDATE SET "
                            "content_html = excluded.content_html, "
                            "content_plain = excluded.content_plain;",
                            "Failed to prepare content upsert");
    if (!upsertRes.ok()) {
        return {std::nullopt, upsertRes.error};
    }

    SqliteStmt& upsert = *upsertRes.value;
    if (!upsert.bindInt64(1, id) || !upsert.bindText(2, html) || !upsert.bindText(3, plainText)) {
        return {std::nullopt, makeSqliteError(db, "Failed to bind content upsert parameters")};
    }
    if (upsert.step() != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to save node content")};
    }

    if (auto res = deleteFtsRow(db, id); !res.ok()) {
        return res;
    }
    if (!metaRes.value->isDeleted) {
        if (auto res = insertFtsRow(db, id, metaRes.value->title, plainText); !res.ok()) {
            return res;
        }
    }

    return tx.commit();
}

Result<bool> DatabaseRepository::renameNode(NodeId id, const QString& newTitle) {
    QString err;
    sqlite3* db = requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    Transaction tx(db);
    if (auto res = tx.begin(); !res.ok()) {
        return res;
    }

    auto metaRes = fetchNodeMeta(db, id);
    if (!metaRes.ok()) {
        return {std::nullopt, metaRes.error};
    }

    auto updateRes =
        SqliteStmt::prepare(db, "UPDATE nodes SET title = ?, updated_at = ? WHERE id = ?;",
                            "Failed to prepare rename update");
    if (!updateRes.ok()) {
        return {std::nullopt, updateRes.error};
    }

    SqliteStmt& update = *updateRes.value;
    if (!update.bindText(1, newTitle) || !update.bindInt64(2, currentUtcSeconds()) ||
        !update.bindInt64(3, id)) {
        return {std::nullopt, makeSqliteError(db, "Failed to bind rename parameters")};
    }
    if (update.step() != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to rename node")};
    }

    if (auto res = deleteFtsRow(db, id); !res.ok()) {
        return res;
    }
    if (!metaRes.value->isDeleted) {
        QString plainText;
        auto contentStmtRes =
            SqliteStmt::prepare(db, "SELECT content_plain FROM node_contents WHERE node_id = ?;",
                                "Failed to prepare content plain lookup");
        if (!contentStmtRes.ok()) {
            return {std::nullopt, contentStmtRes.error};
        }
        if (!contentStmtRes.value->bindInt64(1, id)) {
            return {std::nullopt, makeSqliteError(db, "Failed to bind node id for FTS rename")};
        }
        const int rc = contentStmtRes.value->step();
        if (rc == SQLITE_ROW) {
            plainText = contentStmtRes.value->columnText(0);
        } else if (rc != SQLITE_DONE) {
            return {std::nullopt, makeSqliteError(db, "Failed to fetch plain text for FTS rename")};
        }

        if (auto res = insertFtsRow(db, id, newTitle, plainText); !res.ok()) {
            return res;
        }
    }

    return tx.commit();
}

Result<bool> DatabaseRepository::reparentAndReorderNode(NodeId id,
                                                        std::optional<NodeId> newParentId,
                                                        int newOrder) {
    QString err;
    sqlite3* db = requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    Transaction tx(db);
    if (auto res = tx.begin(); !res.ok()) {
        return res;
    }

    auto metaRes = fetchNodeMeta(db, id);
    if (!metaRes.ok()) {
        return {std::nullopt, metaRes.error};
    }

    if (newParentId.has_value()) {
        auto parentRes = fetchNodeMeta(db, *newParentId);
        if (!parentRes.ok()) {
            return {std::nullopt, QStringLiteral("Target parent node not found")};
        }
        if (parentRes.value->isDeleted) {
            return {std::nullopt, QStringLiteral("Cannot move node under a trashed parent")};
        }

        auto cycleRes = isSelfOrDescendant(db, id, *newParentId);
        if (!cycleRes.ok()) {
            return {std::nullopt, cycleRes.error};
        }
        if (*cycleRes.value) {
            return {std::nullopt,
                    QStringLiteral("Cannot move a node into itself or its own descendant")};
        }
    }

    auto updateRes = SqliteStmt::prepare(
        db, "UPDATE nodes SET parent_id = ?, sort_order = ?, updated_at = ? WHERE id = ?;",
        "Failed to prepare reparent update");
    if (!updateRes.ok()) {
        return {std::nullopt, updateRes.error};
    }

    SqliteStmt& update = *updateRes.value;
    if (!update.bindOptionalInt64(1, newParentId) || !update.bindInt(2, newOrder) ||
        !update.bindInt64(3, currentUtcSeconds()) || !update.bindInt64(4, id)) {
        return {std::nullopt, makeSqliteError(db, "Failed to bind reparent parameters")};
    }
    if (update.step() != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to reparent node")};
    }

    return tx.commit();
}

Result<NodeId> DatabaseRepository::duplicateSubtree(NodeId rootId) {
    QString err;
    sqlite3* db = requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    Transaction tx(db);
    if (auto res = tx.begin(); !res.ok()) {
        return {std::nullopt, res.error};
    }

    auto rootRes = fetchNodeMeta(db, rootId);
    if (!rootRes.ok()) {
        return {std::nullopt, rootRes.error};
    }

    // Collect subtree in BFS order so every parent precedes its children.
    std::vector<NodeMeta> subtree;
    subtree.push_back(*rootRes.value);
    std::queue<NodeId> frontier;
    frontier.push(rootId);

    const bool copyDeleted = rootRes.value->isDeleted;
    auto childrenStmtRes = SqliteStmt::prepare(
        db,
        copyDeleted ? "SELECT id, parent_id, sort_order, title, is_deleted, deleted_at "
                      "FROM nodes WHERE parent_id = ? ORDER BY sort_order ASC, id ASC;"
                    : "SELECT id, parent_id, sort_order, title, is_deleted, deleted_at "
                      "FROM nodes WHERE parent_id = ? AND is_deleted = 0 "
                      "ORDER BY sort_order ASC, id ASC;",
        "Failed to prepare child lookup for duplication");
    if (!childrenStmtRes.ok()) {
        return {std::nullopt, childrenStmtRes.error};
    }
    SqliteStmt& childrenStmt = *childrenStmtRes.value;

    while (!frontier.empty()) {
        const NodeId currentParent = frontier.front();
        frontier.pop();

        childrenStmt.reset();
        if (!childrenStmt.bindInt64(1, currentParent)) {
            return {std::nullopt, makeSqliteError(db, "Failed to bind parent id for duplication")};
        }

        int rc = SQLITE_OK;
        while ((rc = childrenStmt.step()) == SQLITE_ROW) {
            NodeMeta child;
            child.id = childrenStmt.columnInt64(0);
            if (!childrenStmt.columnIsNull(1)) {
                child.parentId = childrenStmt.columnInt64(1);
            }
            child.sortOrder = childrenStmt.columnInt(2);
            child.title = childrenStmt.columnText(3);
            child.isDeleted = childrenStmt.columnInt(4) != 0;
            child.deletedAt = childrenStmt.columnIsNull(5) ? 0 : childrenStmt.columnInt64(5);
            frontier.push(child.id);
            subtree.push_back(std::move(child));
        }
        if (rc != SQLITE_DONE) {
            return {std::nullopt, makeSqliteError(db, "Failed to scan subtree for duplication")};
        }
    }

    auto insertNodeRes = SqliteStmt::prepare(
        db,
        "INSERT INTO nodes (parent_id, sort_order, title, is_deleted, deleted_at, created_at, "
        "updated_at) VALUES (?, ?, ?, ?, ?, ?, ?);",
        "Failed to prepare duplicate node insert");
    if (!insertNodeRes.ok()) {
        return {std::nullopt, insertNodeRes.error};
    }
    auto copyContentRes = SqliteStmt::prepare(
        db,
        "INSERT INTO node_contents (node_id, content_html, content_plain) "
        "SELECT ?, content_html, content_plain FROM node_contents WHERE node_id = ?;",
        "Failed to prepare duplicate content copy");
    if (!copyContentRes.ok()) {
        return {std::nullopt, copyContentRes.error};
    }
    auto emptyContentRes = SqliteStmt::prepare(
        db, "INSERT INTO node_contents (node_id, content_html, content_plain) VALUES (?, '', '');",
        "Failed to prepare empty duplicate content insert");
    if (!emptyContentRes.ok()) {
        return {std::nullopt, emptyContentRes.error};
    }
    auto copyRefsRes =
        SqliteStmt::prepare(db,
                            "INSERT OR IGNORE INTO node_image_refs (node_id, image_id) "
                            "SELECT ?, image_id FROM node_image_refs WHERE node_id = ?;",
                            "Failed to prepare duplicate image ref copy");
    if (!copyRefsRes.ok()) {
        return {std::nullopt, copyRefsRes.error};
    }
    auto copyFtsRes = SqliteStmt::prepare(
        db,
        "INSERT INTO nodes_fts (rowid, title, content_plain) "
        "SELECT ?, ?, COALESCE(content_plain, '') FROM node_contents WHERE node_id = ?;",
        "Failed to prepare duplicate FTS copy");
    if (!copyFtsRes.ok()) {
        return {std::nullopt, copyFtsRes.error};
    }

    const std::int64_t now = currentUtcSeconds();
    std::unordered_map<NodeId, NodeId> idMap;
    idMap.reserve(subtree.size());

    for (const NodeMeta& node : subtree) {
        const std::optional<NodeId> newParent =
            (node.id == rootId) ? node.parentId : std::optional<NodeId>(idMap.at(*node.parentId));
        const int newOrder = (node.id == rootId) ? (node.sortOrder + 1) : node.sortOrder;

        insertNodeRes.value->reset();
        if (!insertNodeRes.value->bindOptionalInt64(1, newParent) ||
            !insertNodeRes.value->bindInt(2, newOrder) ||
            !insertNodeRes.value->bindText(3, node.title) ||
            !insertNodeRes.value->bindInt(4, node.isDeleted ? 1 : 0) ||
            !insertNodeRes.value->bindOptionalInt64(
                5, node.isDeleted ? std::optional<std::int64_t>(node.deletedAt) : std::nullopt) ||
            !insertNodeRes.value->bindInt64(6, now) || !insertNodeRes.value->bindInt64(7, now)) {
            return {std::nullopt, makeSqliteError(db, "Failed to bind duplicate node parameters")};
        }
        if (insertNodeRes.value->step() != SQLITE_DONE) {
            return {std::nullopt, makeSqliteError(db, "Failed to insert duplicate node")};
        }

        const NodeId newId = static_cast<NodeId>(sqlite3_last_insert_rowid(db));
        idMap.emplace(node.id, newId);

        copyContentRes.value->reset();
        if (!copyContentRes.value->bindInt64(1, newId) ||
            !copyContentRes.value->bindInt64(2, node.id) ||
            copyContentRes.value->step() != SQLITE_DONE) {
            return {std::nullopt, makeSqliteError(db, "Failed to copy duplicate node content")};
        }
        if (sqlite3_changes(db) == 0) {
            emptyContentRes.value->reset();
            if (!emptyContentRes.value->bindInt64(1, newId) ||
                emptyContentRes.value->step() != SQLITE_DONE) {
                return {std::nullopt,
                        makeSqliteError(db, "Failed to create empty duplicate content row")};
            }
        }

        copyRefsRes.value->reset();
        if (!copyRefsRes.value->bindInt64(1, newId) || !copyRefsRes.value->bindInt64(2, node.id) ||
            copyRefsRes.value->step() != SQLITE_DONE) {
            return {std::nullopt, makeSqliteError(db, "Failed to copy duplicate image refs")};
        }

        if (!node.isDeleted) {
            copyFtsRes.value->reset();
            if (!copyFtsRes.value->bindInt64(1, newId) ||
                !copyFtsRes.value->bindText(2, node.title) ||
                !copyFtsRes.value->bindInt64(3, newId) || copyFtsRes.value->step() != SQLITE_DONE) {
                return {std::nullopt, makeSqliteError(db, "Failed to copy duplicate FTS entry")};
            }
        }
    }

    if (auto res = tx.commit(); !res.ok()) {
        return {std::nullopt, res.error};
    }
    return {idMap.at(rootId), {}};
}

Result<bool> DatabaseRepository::moveToTrash(NodeId id, std::int64_t timestampUtc) {
    QString err;
    sqlite3* db = requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    Transaction tx(db);
    if (auto res = tx.begin(); !res.ok()) {
        return res;
    }

    if (auto metaRes = fetchNodeMeta(db, id); !metaRes.ok()) {
        return {std::nullopt, metaRes.error};
    }

    auto ftsStmtRes = SqliteStmt::prepare(db,
                                          "WITH RECURSIVE subtree(id) AS ("
                                          "  SELECT id FROM nodes WHERE id = ?"
                                          "  UNION ALL"
                                          "  SELECT n.id FROM nodes n "
                                          "  JOIN subtree s ON n.parent_id = s.id"
                                          ") "
                                          "DELETE FROM nodes_fts "
                                          "WHERE rowid IN (SELECT id FROM subtree);",
                                          "Failed to prepare FTS trash removal");
    if (!ftsStmtRes.ok()) {
        return {std::nullopt, ftsStmtRes.error};
    }
    if (!ftsStmtRes.value->bindInt64(1, id) || ftsStmtRes.value->step() != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to remove trashed subtree from FTS")};
    }

    auto updateStmtRes = SqliteStmt::prepare(db,
                                             "WITH RECURSIVE subtree(id) AS ("
                                             "  SELECT id FROM nodes WHERE id = ?"
                                             "  UNION ALL"
                                             "  SELECT n.id FROM nodes n "
                                             "  JOIN subtree s ON n.parent_id = s.id"
                                             ") "
                                             "UPDATE nodes "
                                             "SET is_deleted = 1, deleted_at = ?, updated_at = ? "
                                             "WHERE id IN (SELECT id FROM subtree);",
                                             "Failed to prepare trash update");
    if (!updateStmtRes.ok()) {
        return {std::nullopt, updateStmtRes.error};
    }
    if (!updateStmtRes.value->bindInt64(1, id) ||
        !updateStmtRes.value->bindInt64(2, timestampUtc) ||
        !updateStmtRes.value->bindInt64(3, timestampUtc) ||
        updateStmtRes.value->step() != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to move subtree to trash")};
    }

    return tx.commit();
}

Result<bool> DatabaseRepository::restoreFromTrash(NodeId id) {
    QString err;
    sqlite3* db = requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    Transaction tx(db);
    if (auto res = tx.begin(); !res.ok()) {
        return res;
    }

    auto metaRes = fetchNodeMeta(db, id);
    if (!metaRes.ok()) {
        return {std::nullopt, metaRes.error};
    }

    bool promoteToRoot = false;
    if (metaRes.value->parentId.has_value()) {
        auto parentRes = fetchNodeMeta(db, *metaRes.value->parentId);
        if (!parentRes.ok() || parentRes.value->isDeleted) {
            promoteToRoot = true;
        }
    }

    const std::int64_t now = currentUtcSeconds();
    auto restoreStmtRes = SqliteStmt::prepare(db,
                                              "WITH RECURSIVE subtree(id) AS ("
                                              "  SELECT id FROM nodes WHERE id = ?"
                                              "  UNION ALL"
                                              "  SELECT n.id FROM nodes n "
                                              "  JOIN subtree s ON n.parent_id = s.id"
                                              ") "
                                              "UPDATE nodes "
                                              "SET is_deleted = 0, deleted_at = NULL, "
                                              "updated_at = ? "
                                              "WHERE id IN (SELECT id FROM subtree);",
                                              "Failed to prepare trash restore update");
    if (!restoreStmtRes.ok()) {
        return {std::nullopt, restoreStmtRes.error};
    }
    if (!restoreStmtRes.value->bindInt64(1, id) || !restoreStmtRes.value->bindInt64(2, now) ||
        restoreStmtRes.value->step() != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to restore subtree from trash")};
    }

    if (promoteToRoot) {
        auto promoteRes = SqliteStmt::prepare(db, "UPDATE nodes SET parent_id = NULL WHERE id = ?;",
                                              "Failed to prepare root promotion update");
        if (!promoteRes.ok()) {
            return {std::nullopt, promoteRes.error};
        }
        if (!promoteRes.value->bindInt64(1, id) || promoteRes.value->step() != SQLITE_DONE) {
            return {std::nullopt, makeSqliteError(db, "Failed to promote restored node to root")};
        }
    }

    // Remove any existing FTS rows for this subtree before re-inserting to prevent duplicates.
    auto ftsDeleteRes = SqliteStmt::prepare(db,
                                            "WITH RECURSIVE subtree(id) AS ("
                                            "  SELECT id FROM nodes WHERE id = ?"
                                            "  UNION ALL"
                                            "  SELECT n.id FROM nodes n "
                                            "  JOIN subtree s ON n.parent_id = s.id"
                                            ") "
                                            "DELETE FROM nodes_fts "
                                            "WHERE rowid IN (SELECT id FROM subtree);",
                                            "Failed to prepare FTS cleanup on restore");
    if (!ftsDeleteRes.ok()) {
        return {std::nullopt, ftsDeleteRes.error};
    }
    if (!ftsDeleteRes.value->bindInt64(1, id) || ftsDeleteRes.value->step() != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to clear FTS before restore")};
    }

    auto ftsInsertRes = SqliteStmt::prepare(db,
                                            "WITH RECURSIVE subtree(id) AS ("
                                            "  SELECT id FROM nodes WHERE id = ?"
                                            "  UNION ALL"
                                            "  SELECT n.id FROM nodes n "
                                            "  JOIN subtree s ON n.parent_id = s.id"
                                            ") "
                                            "INSERT INTO nodes_fts (rowid, title, content_plain) "
                                            "SELECT n.id, n.title, COALESCE(c.content_plain, '') "
                                            "FROM nodes n "
                                            "LEFT JOIN node_contents c ON c.node_id = n.id "
                                            "WHERE n.id IN (SELECT id FROM subtree);",
                                            "Failed to prepare FTS re-insert on restore");
    if (!ftsInsertRes.ok()) {
        return {std::nullopt, ftsInsertRes.error};
    }
    if (!ftsInsertRes.value->bindInt64(1, id) || ftsInsertRes.value->step() != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to re-insert restored subtree into FTS")};
    }

    return tx.commit();
}

Result<bool> DatabaseRepository::deletePermanently(NodeId id) {
    QString err;
    sqlite3* db = requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    Transaction tx(db);
    if (auto res = tx.begin(); !res.ok()) {
        return res;
    }

    if (auto metaRes = fetchNodeMeta(db, id); !metaRes.ok()) {
        return {std::nullopt, metaRes.error};
    }

    auto ftsStmtRes = SqliteStmt::prepare(db,
                                          "WITH RECURSIVE subtree(id) AS ("
                                          "  SELECT id FROM nodes WHERE id = ?"
                                          "  UNION ALL"
                                          "  SELECT n.id FROM nodes n "
                                          "  JOIN subtree s ON n.parent_id = s.id"
                                          ") "
                                          "DELETE FROM nodes_fts "
                                          "WHERE rowid IN (SELECT id FROM subtree);",
                                          "Failed to prepare FTS permanent delete");
    if (!ftsStmtRes.ok()) {
        return {std::nullopt, ftsStmtRes.error};
    }
    if (!ftsStmtRes.value->bindInt64(1, id) || ftsStmtRes.value->step() != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to remove deleted subtree from FTS")};
    }

    auto deleteRes = SqliteStmt::prepare(db, "DELETE FROM nodes WHERE id = ?;",
                                         "Failed to prepare permanent node delete");
    if (!deleteRes.ok()) {
        return {std::nullopt, deleteRes.error};
    }
    if (!deleteRes.value->bindInt64(1, id) || deleteRes.value->step() != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to delete node permanently")};
    }

    if (auto res = cleanupOrphanImages(db); !res.ok()) {
        return res;
    }

    return tx.commit();
}

Result<int> DatabaseRepository::purgeExpiredTrash(int retentionDays, std::int64_t nowUtc) {
    QString err;
    sqlite3* db = requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }
    if (retentionDays < 0) {
        return {std::nullopt, QStringLiteral("Retention days cannot be negative")};
    }

    const std::int64_t cutoff =
        nowUtc - (static_cast<std::int64_t>(retentionDays) * kSecondsPerDay);

    Transaction tx(db);
    if (auto res = tx.begin(); !res.ok()) {
        return {std::nullopt, res.error};
    }

    auto countStmtRes =
        SqliteStmt::prepare(db,
                            "WITH RECURSIVE expired(id) AS ("
                            "  SELECT id FROM nodes "
                            "  WHERE is_deleted = 1 AND deleted_at IS NOT NULL AND deleted_at <= ?"
                            "  UNION ALL"
                            "  SELECT n.id FROM nodes n "
                            "  JOIN expired e ON n.parent_id = e.id"
                            ") "
                            "SELECT COUNT(DISTINCT id) FROM expired;",
                            "Failed to prepare expired trash count query");
    if (!countStmtRes.ok()) {
        return {std::nullopt, countStmtRes.error};
    }
    if (!countStmtRes.value->bindInt64(1, cutoff)) {
        return {std::nullopt, makeSqliteError(db, "Failed to bind purge cutoff")};
    }

    int purgedCount = 0;
    const int countRc = countStmtRes.value->step();
    if (countRc == SQLITE_ROW) {
        purgedCount = countStmtRes.value->columnInt(0);
    } else if (countRc != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to count expired trash nodes")};
    }

    if (purgedCount == 0) {
        if (auto res = tx.commit(); !res.ok()) {
            return {std::nullopt, res.error};
        }
        return {0, {}};
    }

    auto ftsStmtRes =
        SqliteStmt::prepare(db,
                            "WITH RECURSIVE expired(id) AS ("
                            "  SELECT id FROM nodes "
                            "  WHERE is_deleted = 1 AND deleted_at IS NOT NULL AND deleted_at <= ?"
                            "  UNION ALL"
                            "  SELECT n.id FROM nodes n "
                            "  JOIN expired e ON n.parent_id = e.id"
                            ") "
                            "DELETE FROM nodes_fts WHERE rowid IN (SELECT id FROM expired);",
                            "Failed to prepare expired FTS cleanup");
    if (!ftsStmtRes.ok()) {
        return {std::nullopt, ftsStmtRes.error};
    }
    if (!ftsStmtRes.value->bindInt64(1, cutoff) || ftsStmtRes.value->step() != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to remove expired nodes from FTS")};
    }

    auto deleteRes = SqliteStmt::prepare(
        db,
        "DELETE FROM nodes WHERE is_deleted = 1 AND deleted_at IS NOT NULL AND deleted_at <= ?;",
        "Failed to prepare expired trash delete");
    if (!deleteRes.ok()) {
        return {std::nullopt, deleteRes.error};
    }
    if (!deleteRes.value->bindInt64(1, cutoff) || deleteRes.value->step() != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to purge expired trash nodes")};
    }

    if (auto res = cleanupOrphanImages(db); !res.ok()) {
        return {std::nullopt, res.error};
    }

    if (auto res = tx.commit(); !res.ok()) {
        return {std::nullopt, res.error};
    }
    return {purgedCount, {}};
}

Result<ImageId> DatabaseRepository::storeImage(NodeId nodeId, const EncodedImage& img,
                                               bool enableDedup) {
    QString err;
    sqlite3* db = requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }
    if (img.webpBlob.isEmpty()) {
        return {std::nullopt, QStringLiteral("Image BLOB cannot be empty")};
    }
    if (img.width <= 0 || img.height <= 0) {
        return {std::nullopt, QStringLiteral("Image dimensions must be positive")};
    }

    Transaction tx(db);
    if (auto res = tx.begin(); !res.ok()) {
        return {std::nullopt, res.error};
    }

    if (auto metaRes = fetchNodeMeta(db, nodeId); !metaRes.ok()) {
        return {std::nullopt, metaRes.error};
    }

    std::optional<ImageId> imageId;
    if (enableDedup && !img.sha256.isEmpty()) {
        auto lookupRes =
            SqliteStmt::prepare(db, "SELECT id FROM node_images WHERE sha256_hash = ? LIMIT 1;",
                                "Failed to prepare image dedup lookup");
        if (!lookupRes.ok()) {
            return {std::nullopt, lookupRes.error};
        }
        if (!lookupRes.value->bindBlob(1, img.sha256)) {
            return {std::nullopt, makeSqliteError(db, "Failed to bind SHA-256 hash")};
        }
        const int rc = lookupRes.value->step();
        if (rc == SQLITE_ROW) {
            imageId = lookupRes.value->columnInt64(0);
        } else if (rc != SQLITE_DONE) {
            return {std::nullopt, makeSqliteError(db, "Failed to check existing image hash")};
        }
    }

    if (!imageId.has_value()) {
        auto insertRes = SqliteStmt::prepare(
            db,
            "INSERT INTO node_images (sha256_hash, webp_blob, width, height, byte_size, "
            "created_at) VALUES (?, ?, ?, ?, ?, ?);",
            "Failed to prepare image insert");
        if (!insertRes.ok()) {
            return {std::nullopt, insertRes.error};
        }

        SqliteStmt& insert = *insertRes.value;
        const bool hashBound =
            img.sha256.isEmpty() ? insert.bindNull(1) : insert.bindBlob(1, img.sha256);
        if (!hashBound || !insert.bindBlob(2, img.webpBlob) || !insert.bindInt(3, img.width) ||
            !insert.bindInt(4, img.height) ||
            !insert.bindInt64(5, static_cast<std::int64_t>(img.webpBlob.size())) ||
            !insert.bindInt64(6, currentUtcSeconds())) {
            return {std::nullopt, makeSqliteError(db, "Failed to bind image insert parameters")};
        }
        if (insert.step() != SQLITE_DONE) {
            return {std::nullopt, makeSqliteError(db, "Failed to insert image BLOB")};
        }
        imageId = static_cast<ImageId>(sqlite3_last_insert_rowid(db));
    }

    auto refRes = SqliteStmt::prepare(
        db, "INSERT OR IGNORE INTO node_image_refs (node_id, image_id) VALUES (?, ?);",
        "Failed to prepare image ref insert");
    if (!refRes.ok()) {
        return {std::nullopt, refRes.error};
    }
    if (!refRes.value->bindInt64(1, nodeId) || !refRes.value->bindInt64(2, *imageId) ||
        refRes.value->step() != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to insert image reference")};
    }

    if (auto res = tx.commit(); !res.ok()) {
        return {std::nullopt, res.error};
    }
    return {*imageId, {}};
}

Result<QByteArray> DatabaseRepository::loadImageBlob(ImageId imageId) {
    QString err;
    sqlite3* db = requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    auto stmtRes = SqliteStmt::prepare(db, "SELECT webp_blob FROM node_images WHERE id = ?;",
                                       "Failed to prepare image blob lookup");
    if (!stmtRes.ok()) {
        return {std::nullopt, stmtRes.error};
    }

    SqliteStmt& stmt = *stmtRes.value;
    if (!stmt.bindInt64(1, imageId)) {
        return {std::nullopt, makeSqliteError(db, "Failed to bind image id")};
    }

    const int rc = stmt.step();
    if (rc == SQLITE_DONE) {
        return {std::nullopt, QStringLiteral("Image not found")};
    }
    if (rc != SQLITE_ROW) {
        return {std::nullopt, makeSqliteError(db, "Failed to load image blob")};
    }
    return {stmt.columnBlob(0), {}};
}

Result<bool> DatabaseRepository::syncNodeImageRefs(NodeId nodeId,
                                                   const std::vector<ImageId>& referencedIds) {
    QString err;
    sqlite3* db = requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    Transaction tx(db);
    if (auto res = tx.begin(); !res.ok()) {
        return res;
    }

    if (auto metaRes = fetchNodeMeta(db, nodeId); !metaRes.ok()) {
        return {std::nullopt, metaRes.error};
    }

    auto deleteRefsRes = SqliteStmt::prepare(db, "DELETE FROM node_image_refs WHERE node_id = ?;",
                                             "Failed to prepare image refs clear");
    if (!deleteRefsRes.ok()) {
        return {std::nullopt, deleteRefsRes.error};
    }
    if (!deleteRefsRes.value->bindInt64(1, nodeId) || deleteRefsRes.value->step() != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to clear node image refs")};
    }

    auto insertRefRes =
        SqliteStmt::prepare(db,
                            "INSERT OR IGNORE INTO node_image_refs (node_id, image_id) "
                            "SELECT ?, id FROM node_images WHERE id = ?;",
                            "Failed to prepare image ref sync insert");
    if (!insertRefRes.ok()) {
        return {std::nullopt, insertRefRes.error};
    }

    SqliteStmt& insertRef = *insertRefRes.value;
    for (const ImageId imageId : referencedIds) {
        insertRef.reset();
        if (!insertRef.bindInt64(1, nodeId) || !insertRef.bindInt64(2, imageId) ||
            insertRef.step() != SQLITE_DONE) {
            return {std::nullopt, makeSqliteError(db, "Failed to insert synced image ref")};
        }
    }

    if (auto res = cleanupOrphanImages(db); !res.ok()) {
        return res;
    }

    return tx.commit();
}

Result<std::vector<SearchHit>> DatabaseRepository::searchFts(const QString& query) {
    QString err;
    sqlite3* db = requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    const QString ftsQuery = sanitizeFtsQuery(query);
    if (ftsQuery.isEmpty()) {
        return {std::vector<SearchHit>{}, {}};
    }

    auto stmtRes = SqliteStmt::prepare(
        db,
        "SELECT nodes_fts.rowid, n.title, snippet(nodes_fts, -1, '', '', '...', 12) "
        "FROM nodes_fts "
        "JOIN nodes n ON n.id = nodes_fts.rowid "
        "WHERE nodes_fts MATCH ? AND n.is_deleted = 0 "
        "ORDER BY bm25(nodes_fts), n.id ASC;",
        "Failed to prepare FTS search query");
    if (!stmtRes.ok()) {
        return {std::nullopt, stmtRes.error};
    }

    SqliteStmt& stmt = *stmtRes.value;
    if (!stmt.bindText(1, ftsQuery)) {
        return {std::nullopt, makeSqliteError(db, "Failed to bind FTS search query")};
    }

    std::vector<SearchHit> hits;
    int rc = SQLITE_OK;
    while ((rc = stmt.step()) == SQLITE_ROW) {
        SearchHit hit;
        hit.nodeId = stmt.columnInt64(0);
        hit.title = stmt.columnText(1);
        hit.snippet = stmt.columnText(2);
        hits.push_back(std::move(hit));
    }

    if (rc != SQLITE_DONE) {
        return {std::nullopt, makeSqliteError(db, "Failed to execute FTS search")};
    }
    return {std::move(hits), {}};
}

} // namespace ste
