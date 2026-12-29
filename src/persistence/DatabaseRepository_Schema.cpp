#include "persistence/DatabaseRepository.h"
#include "persistence/DatabaseRepository_Internal.h"

namespace ste {

DatabaseRepository::DatabaseRepository(SqliteConnection& conn) : m_conn(conn) {
}

Result<bool> DatabaseRepository::initializeSchema() {
    QString err;
    sqlite3* db = detail::requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    detail::Transaction tx(db);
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

    if (auto res = detail::execSql(db, kSchemaSql, "Failed to initialize schema"); !res.ok()) {
        return res;
    }

    auto versionStmtRes =
        detail::SqliteStmt::prepare(db, "PRAGMA user_version;", "Failed to read user_version");
    if (!versionStmtRes.ok()) {
        return {std::nullopt, versionStmtRes.error};
    }

    int currentVersion = 0;
    const int stepRc = versionStmtRes.value->step();
    if (stepRc == SQLITE_ROW) {
        currentVersion = versionStmtRes.value->columnInt(0);
    } else if (stepRc != SQLITE_DONE) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to step user_version query")};
    }

    if (currentVersion == 0) {
        if (auto res =
                detail::execSql(db, "PRAGMA user_version = 1;", "Failed to set user_version");
            !res.ok()) {
            return res;
        }
    }

    return tx.commit();
}

} // namespace ste
