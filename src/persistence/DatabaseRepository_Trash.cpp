#include "persistence/DatabaseRepository.h"
#include "persistence/DatabaseRepository_Internal.h"

namespace ste {

namespace {

constexpr std::int64_t kSecondsPerDay = 86400;

} // namespace

Result<std::vector<NodeMeta>> DatabaseRepository::loadTrashNodes() {
    QString err;
    sqlite3* db = detail::requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }
    return detail::loadNodesByDeletedFlag(db, true);
}

Result<bool> DatabaseRepository::moveToTrash(NodeId id, std::int64_t timestampUtc) {
    QString err;
    sqlite3* db = detail::requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    detail::Transaction tx(db);
    if (auto res = tx.begin(); !res.ok()) {
        return res;
    }

    if (auto metaRes = detail::fetchNodeMeta(db, id); !metaRes.ok()) {
        return {std::nullopt, metaRes.error};
    }

    auto ftsStmtRes = detail::SqliteStmt::prepare(db,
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
        return {std::nullopt,
                detail::makeSqliteError(db, "Failed to remove trashed subtree from FTS")};
    }

    auto updateStmtRes =
        detail::SqliteStmt::prepare(db,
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
        return {std::nullopt, detail::makeSqliteError(db, "Failed to move subtree to trash")};
    }

    return tx.commit();
}

Result<bool> DatabaseRepository::restoreFromTrash(NodeId id) {
    QString err;
    sqlite3* db = detail::requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    detail::Transaction tx(db);
    if (auto res = tx.begin(); !res.ok()) {
        return res;
    }

    auto metaRes = detail::fetchNodeMeta(db, id);
    if (!metaRes.ok()) {
        return {std::nullopt, metaRes.error};
    }

    bool promoteToRoot = false;
    if (metaRes.value->parentId.has_value()) {
        auto parentRes = detail::fetchNodeMeta(db, *metaRes.value->parentId);
        if (!parentRes.ok() || parentRes.value->isDeleted) {
            promoteToRoot = true;
        }
    }

    const std::int64_t now = detail::currentUtcSeconds();
    auto restoreStmtRes = detail::SqliteStmt::prepare(db,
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
        return {std::nullopt, detail::makeSqliteError(db, "Failed to restore subtree from trash")};
    }

    if (promoteToRoot) {
        auto promoteRes =
            detail::SqliteStmt::prepare(db, "UPDATE nodes SET parent_id = NULL WHERE id = ?;",
                                        "Failed to prepare root promotion update");
        if (!promoteRes.ok()) {
            return {std::nullopt, promoteRes.error};
        }
        if (!promoteRes.value->bindInt64(1, id) || promoteRes.value->step() != SQLITE_DONE) {
            return {std::nullopt,
                    detail::makeSqliteError(db, "Failed to promote restored node to root")};
        }
    }

    // Remove any existing FTS rows for this subtree before re-inserting to prevent duplicates.
    auto ftsDeleteRes = detail::SqliteStmt::prepare(db,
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
        return {std::nullopt, detail::makeSqliteError(db, "Failed to clear FTS before restore")};
    }

    auto ftsInsertRes =
        detail::SqliteStmt::prepare(db,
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
        return {std::nullopt,
                detail::makeSqliteError(db, "Failed to re-insert restored subtree into FTS")};
    }

    return tx.commit();
}

Result<bool> DatabaseRepository::deletePermanently(NodeId id) {
    QString err;
    sqlite3* db = detail::requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    detail::Transaction tx(db);
    if (auto res = tx.begin(); !res.ok()) {
        return res;
    }

    if (auto metaRes = detail::fetchNodeMeta(db, id); !metaRes.ok()) {
        return {std::nullopt, metaRes.error};
    }

    auto ftsStmtRes = detail::SqliteStmt::prepare(db,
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
        return {std::nullopt,
                detail::makeSqliteError(db, "Failed to remove deleted subtree from FTS")};
    }

    auto deleteRes = detail::SqliteStmt::prepare(db, "DELETE FROM nodes WHERE id = ?;",
                                                 "Failed to prepare permanent node delete");
    if (!deleteRes.ok()) {
        return {std::nullopt, deleteRes.error};
    }
    if (!deleteRes.value->bindInt64(1, id) || deleteRes.value->step() != SQLITE_DONE) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to delete node permanently")};
    }

    if (auto res = detail::cleanupOrphanImages(db); !res.ok()) {
        return res;
    }

    return tx.commit();
}

Result<int> DatabaseRepository::purgeExpiredTrash(int retentionDays, std::int64_t nowUtc) {
    QString err;
    sqlite3* db = detail::requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }
    if (retentionDays < 0) {
        return {std::nullopt, QStringLiteral("Retention days cannot be negative")};
    }

    const std::int64_t cutoff =
        nowUtc - (static_cast<std::int64_t>(retentionDays) * kSecondsPerDay);

    detail::Transaction tx(db);
    if (auto res = tx.begin(); !res.ok()) {
        return {std::nullopt, res.error};
    }

    auto countStmtRes = detail::SqliteStmt::prepare(
        db,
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
        return {std::nullopt, detail::makeSqliteError(db, "Failed to bind purge cutoff")};
    }

    int purgedCount = 0;
    const int countRc = countStmtRes.value->step();
    if (countRc == SQLITE_ROW) {
        purgedCount = countStmtRes.value->columnInt(0);
    } else if (countRc != SQLITE_DONE) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to count expired trash nodes")};
    }

    if (purgedCount == 0) {
        if (auto res = tx.commit(); !res.ok()) {
            return {std::nullopt, res.error};
        }
        return {0, {}};
    }

    auto ftsStmtRes = detail::SqliteStmt::prepare(
        db,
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
        return {std::nullopt,
                detail::makeSqliteError(db, "Failed to remove expired nodes from FTS")};
    }

    auto deleteRes = detail::SqliteStmt::prepare(
        db,
        "DELETE FROM nodes WHERE is_deleted = 1 AND deleted_at IS NOT NULL AND deleted_at <= ?;",
        "Failed to prepare expired trash delete");
    if (!deleteRes.ok()) {
        return {std::nullopt, deleteRes.error};
    }
    if (!deleteRes.value->bindInt64(1, cutoff) || deleteRes.value->step() != SQLITE_DONE) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to purge expired trash nodes")};
    }

    if (auto res = detail::cleanupOrphanImages(db); !res.ok()) {
        return {std::nullopt, res.error};
    }

    if (auto res = tx.commit(); !res.ok()) {
        return {std::nullopt, res.error};
    }
    return {purgedCount, {}};
}

} // namespace ste
