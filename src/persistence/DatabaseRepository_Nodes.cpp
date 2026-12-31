#include "persistence/DatabaseRepository.h"
#include "persistence/DatabaseRepository_Internal.h"

#include <queue>

#include <unordered_map>
#include <utility>

namespace ste {

namespace {

Result<bool> deleteFtsRow(sqlite3* db, NodeId id) {
    auto stmtRes = detail::SqliteStmt::prepare(db, "DELETE FROM nodes_fts WHERE rowid = ?;",
                                               "Failed to prepare FTS delete");
    if (!stmtRes.ok()) {
        return {std::nullopt, stmtRes.error};
    }
    detail::SqliteStmt& stmt = *stmtRes.value;
    if (!stmt.bindInt64(1, id)) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to bind FTS delete rowid")};
    }
    if (stmt.step() != SQLITE_DONE) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to delete FTS row")};
    }
    return {true, {}};
}

Result<bool> insertFtsRow(sqlite3* db, NodeId id, const QString& title, const QString& plainText) {
    auto stmtRes = detail::SqliteStmt::prepare(
        db, "INSERT INTO nodes_fts (rowid, title, content_plain) VALUES (?, ?, ?);",
        "Failed to prepare FTS insert");
    if (!stmtRes.ok()) {
        return {std::nullopt, stmtRes.error};
    }
    detail::SqliteStmt& stmt = *stmtRes.value;
    if (!stmt.bindInt64(1, id) || !stmt.bindText(2, title) || !stmt.bindText(3, plainText)) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to bind FTS insert values")};
    }
    if (stmt.step() != SQLITE_DONE) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to insert FTS row")};
    }
    return {true, {}};
}

Result<bool> isSelfOrDescendant(sqlite3* db, NodeId ancestorId, NodeId candidateId) {
    if (ancestorId == candidateId) {
        return {true, {}};
    }

    auto stmtRes = detail::SqliteStmt::prepare(db,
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

    detail::SqliteStmt& stmt = *stmtRes.value;
    if (!stmt.bindInt64(1, ancestorId) || !stmt.bindInt64(2, candidateId)) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to bind cycle check parameters")};
    }

    const int rc = stmt.step();
    if (rc == SQLITE_ROW) {
        return {true, {}};
    }
    if (rc == SQLITE_DONE) {
        return {false, {}};
    }
    return {std::nullopt, detail::makeSqliteError(db, "Failed to execute cycle check")};
}

} // namespace

Result<std::vector<NodeMeta>> DatabaseRepository::loadAllActiveNodes() {
    QString err;
    sqlite3* db = detail::requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }
    return detail::loadNodesByDeletedFlag(db, false);
}

Result<NodeContent> DatabaseRepository::loadNodeContent(NodeId id) {
    QString err;
    sqlite3* db = detail::requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    auto stmtRes = detail::SqliteStmt::prepare(
        db, "SELECT node_id, content_html, content_plain FROM node_contents WHERE node_id = ?;",
        "Failed to prepare node content lookup");
    if (!stmtRes.ok()) {
        return {std::nullopt, stmtRes.error};
    }

    detail::SqliteStmt& stmt = *stmtRes.value;
    if (!stmt.bindInt64(1, id)) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to bind node id")};
    }

    const int rc = stmt.step();
    if (rc == SQLITE_DONE) {
        return {std::nullopt, QStringLiteral("Node content not found")};
    }
    if (rc != SQLITE_ROW) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to load node content")};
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
    sqlite3* db = detail::requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    detail::Transaction tx(db);
    if (auto res = tx.begin(); !res.ok()) {
        return {std::nullopt, res.error};
    }

    if (parentId.has_value()) {
        auto parentRes = detail::fetchNodeMeta(db, *parentId);
        if (!parentRes.ok()) {
            return {std::nullopt, QStringLiteral("Parent node not found")};
        }
        if (parentRes.value->isDeleted) {
            return {std::nullopt, QStringLiteral("Cannot create node under a trashed parent")};
        }
    }

    const std::int64_t now = detail::currentUtcSeconds();
    auto insertNodeRes = detail::SqliteStmt::prepare(
        db,
        "INSERT INTO nodes (parent_id, sort_order, title, is_deleted, deleted_at, created_at, "
        "updated_at) VALUES (?, ?, ?, 0, NULL, ?, ?);",
        "Failed to prepare node insert");
    if (!insertNodeRes.ok()) {
        return {std::nullopt, insertNodeRes.error};
    }

    detail::SqliteStmt& insertNode = *insertNodeRes.value;
    if (!insertNode.bindOptionalInt64(1, parentId) || !insertNode.bindInt(2, sortOrder) ||
        !insertNode.bindText(3, title) || !insertNode.bindInt64(4, now) ||
        !insertNode.bindInt64(5, now)) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to bind node insert parameters")};
    }
    if (insertNode.step() != SQLITE_DONE) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to insert node")};
    }

    const NodeId newId = static_cast<NodeId>(sqlite3_last_insert_rowid(db));

    auto insertContentRes = detail::SqliteStmt::prepare(
        db, "INSERT INTO node_contents (node_id, content_html, content_plain) VALUES (?, '', '');",
        "Failed to prepare node content insert");
    if (!insertContentRes.ok()) {
        return {std::nullopt, insertContentRes.error};
    }
    if (!insertContentRes.value->bindInt64(1, newId) ||
        insertContentRes.value->step() != SQLITE_DONE) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to insert initial node content")};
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

    auto updateNodeRes =
        detail::SqliteStmt::prepare(db, "UPDATE nodes SET updated_at = ? WHERE id = ?;",
                                    "Failed to prepare node timestamp update");
    if (!updateNodeRes.ok()) {
        return {std::nullopt, updateNodeRes.error};
    }
    if (!updateNodeRes.value->bindInt64(1, detail::currentUtcSeconds()) ||
        !updateNodeRes.value->bindInt64(2, id) || updateNodeRes.value->step() != SQLITE_DONE) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to update node timestamp")};
    }

    auto upsertRes = detail::SqliteStmt::prepare(
        db,
        "INSERT INTO node_contents (node_id, content_html, content_plain) "
        "VALUES (?, ?, ?) "
        "ON CONFLICT(node_id) DO UPDATE SET "
        "content_html = excluded.content_html, "
        "content_plain = excluded.content_plain;",
        "Failed to prepare content upsert");
    if (!upsertRes.ok()) {
        return {std::nullopt, upsertRes.error};
    }

    detail::SqliteStmt& upsert = *upsertRes.value;
    if (!upsert.bindInt64(1, id) || !upsert.bindText(2, html) || !upsert.bindText(3, plainText)) {
        return {std::nullopt,
                detail::makeSqliteError(db, "Failed to bind content upsert parameters")};
    }
    if (upsert.step() != SQLITE_DONE) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to save node content")};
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

    auto updateRes =
        detail::SqliteStmt::prepare(db, "UPDATE nodes SET title = ?, updated_at = ? WHERE id = ?;",
                                    "Failed to prepare rename update");
    if (!updateRes.ok()) {
        return {std::nullopt, updateRes.error};
    }

    detail::SqliteStmt& update = *updateRes.value;
    if (!update.bindText(1, newTitle) || !update.bindInt64(2, detail::currentUtcSeconds()) ||
        !update.bindInt64(3, id)) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to bind rename parameters")};
    }
    if (update.step() != SQLITE_DONE) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to rename node")};
    }

    if (auto res = deleteFtsRow(db, id); !res.ok()) {
        return res;
    }
    if (!metaRes.value->isDeleted) {
        QString plainText;
        auto contentStmtRes = detail::SqliteStmt::prepare(
            db, "SELECT content_plain FROM node_contents WHERE node_id = ?;",
            "Failed to prepare content plain lookup");
        if (!contentStmtRes.ok()) {
            return {std::nullopt, contentStmtRes.error};
        }
        if (!contentStmtRes.value->bindInt64(1, id)) {
            return {std::nullopt,
                    detail::makeSqliteError(db, "Failed to bind node id for FTS rename")};
        }
        const int rc = contentStmtRes.value->step();
        if (rc == SQLITE_ROW) {
            plainText = contentStmtRes.value->columnText(0);
        } else if (rc != SQLITE_DONE) {
            return {std::nullopt,
                    detail::makeSqliteError(db, "Failed to fetch plain text for FTS rename")};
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

    if (newParentId.has_value()) {
        auto parentRes = detail::fetchNodeMeta(db, *newParentId);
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

    auto updateRes = detail::SqliteStmt::prepare(
        db, "UPDATE nodes SET parent_id = ?, sort_order = ?, updated_at = ? WHERE id = ?;",
        "Failed to prepare reparent update");
    if (!updateRes.ok()) {
        return {std::nullopt, updateRes.error};
    }

    detail::SqliteStmt& update = *updateRes.value;
    if (!update.bindOptionalInt64(1, newParentId) || !update.bindInt(2, newOrder) ||
        !update.bindInt64(3, detail::currentUtcSeconds()) || !update.bindInt64(4, id)) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to bind reparent parameters")};
    }
    if (update.step() != SQLITE_DONE) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to reparent node")};
    }

    return tx.commit();
}

Result<NodeId> DatabaseRepository::duplicateSubtree(NodeId rootId) {
    QString err;
    sqlite3* db = detail::requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    auto rootRes = detail::fetchNodeMeta(db, rootId);
    if (!rootRes.ok()) {
        return {std::nullopt, rootRes.error};
    }
    return copySubtree(rootId, rootRes.value->parentId, rootRes.value->sortOrder + 1);
}

Result<NodeId> DatabaseRepository::copySubtree(NodeId rootId, std::optional<NodeId> targetParentId,
                                               int targetOrder) {
    QString err;
    sqlite3* db = detail::requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    detail::Transaction tx(db);
    if (auto res = tx.begin(); !res.ok()) {
        return {std::nullopt, res.error};
    }

    auto rootRes = detail::fetchNodeMeta(db, rootId);
    if (!rootRes.ok()) {
        return {std::nullopt, rootRes.error};
    }

    if (targetParentId.has_value()) {
        auto parentRes = detail::fetchNodeMeta(db, *targetParentId);
        if (!parentRes.ok()) {
            return {std::nullopt, QStringLiteral("Target parent node not found")};
        }
        if (parentRes.value->isDeleted) {
            return {std::nullopt, QStringLiteral("Cannot paste node under a trashed parent")};
        }
    }

    // Collect subtree in BFS order so every parent precedes its children.
    std::vector<NodeMeta> subtree;
    subtree.push_back(*rootRes.value);
    std::queue<NodeId> frontier;
    frontier.push(rootId);

    const bool copyDeleted = rootRes.value->isDeleted;
    auto childrenStmtRes = detail::SqliteStmt::prepare(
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
    detail::SqliteStmt& childrenStmt = *childrenStmtRes.value;

    while (!frontier.empty()) {
        const NodeId currentParent = frontier.front();
        frontier.pop();

        childrenStmt.reset();
        if (!childrenStmt.bindInt64(1, currentParent)) {
            return {std::nullopt,
                    detail::makeSqliteError(db, "Failed to bind parent id for duplication")};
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
            return {std::nullopt,
                    detail::makeSqliteError(db, "Failed to scan subtree for duplication")};
        }
    }

    auto insertNodeRes = detail::SqliteStmt::prepare(
        db,
        "INSERT INTO nodes (parent_id, sort_order, title, is_deleted, deleted_at, created_at, "
        "updated_at) VALUES (?, ?, ?, ?, ?, ?, ?);",
        "Failed to prepare duplicate node insert");
    if (!insertNodeRes.ok()) {
        return {std::nullopt, insertNodeRes.error};
    }
    auto copyContentRes = detail::SqliteStmt::prepare(
        db,
        "INSERT INTO node_contents (node_id, content_html, content_plain) "
        "SELECT ?, content_html, content_plain FROM node_contents WHERE node_id = ?;",
        "Failed to prepare duplicate content copy");
    if (!copyContentRes.ok()) {
        return {std::nullopt, copyContentRes.error};
    }
    auto emptyContentRes = detail::SqliteStmt::prepare(
        db, "INSERT INTO node_contents (node_id, content_html, content_plain) VALUES (?, '', '');",
        "Failed to prepare empty duplicate content insert");
    if (!emptyContentRes.ok()) {
        return {std::nullopt, emptyContentRes.error};
    }
    auto copyRefsRes =
        detail::SqliteStmt::prepare(db,
                                    "INSERT OR IGNORE INTO node_image_refs (node_id, image_id) "
                                    "SELECT ?, image_id FROM node_image_refs WHERE node_id = ?;",
                                    "Failed to prepare duplicate image ref copy");
    if (!copyRefsRes.ok()) {
        return {std::nullopt, copyRefsRes.error};
    }
    auto copyFtsRes = detail::SqliteStmt::prepare(
        db,
        "INSERT INTO nodes_fts (rowid, title, content_plain) "
        "SELECT ?, ?, COALESCE(content_plain, '') FROM node_contents WHERE node_id = ?;",
        "Failed to prepare duplicate FTS copy");
    if (!copyFtsRes.ok()) {
        return {std::nullopt, copyFtsRes.error};
    }

    const std::int64_t now = detail::currentUtcSeconds();
    std::unordered_map<NodeId, NodeId> idMap;
    idMap.reserve(subtree.size());

    for (const NodeMeta& node : subtree) {
        const std::optional<NodeId> newParent =
            (node.id == rootId) ? targetParentId : std::optional<NodeId>(idMap.at(*node.parentId));
        const int newOrder = (node.id == rootId) ? targetOrder : node.sortOrder;

        insertNodeRes.value->reset();
        if (!insertNodeRes.value->bindOptionalInt64(1, newParent) ||
            !insertNodeRes.value->bindInt(2, newOrder) ||
            !insertNodeRes.value->bindText(3, node.title) ||
            !insertNodeRes.value->bindInt(4, node.isDeleted ? 1 : 0) ||
            !insertNodeRes.value->bindOptionalInt64(
                5, node.isDeleted ? std::optional<std::int64_t>(node.deletedAt) : std::nullopt) ||
            !insertNodeRes.value->bindInt64(6, now) || !insertNodeRes.value->bindInt64(7, now)) {
            return {std::nullopt,
                    detail::makeSqliteError(db, "Failed to bind duplicate node parameters")};
        }
        if (insertNodeRes.value->step() != SQLITE_DONE) {
            return {std::nullopt, detail::makeSqliteError(db, "Failed to insert duplicate node")};
        }

        const NodeId newId = static_cast<NodeId>(sqlite3_last_insert_rowid(db));
        idMap.emplace(node.id, newId);

        copyContentRes.value->reset();
        if (!copyContentRes.value->bindInt64(1, newId) ||
            !copyContentRes.value->bindInt64(2, node.id) ||
            copyContentRes.value->step() != SQLITE_DONE) {
            return {std::nullopt,
                    detail::makeSqliteError(db, "Failed to copy duplicate node content")};
        }
        if (sqlite3_changes(db) == 0) {
            emptyContentRes.value->reset();
            if (!emptyContentRes.value->bindInt64(1, newId) ||
                emptyContentRes.value->step() != SQLITE_DONE) {
                return {std::nullopt, detail::makeSqliteError(
                                          db, "Failed to create empty duplicate content row")};
            }
        }

        copyRefsRes.value->reset();
        if (!copyRefsRes.value->bindInt64(1, newId) || !copyRefsRes.value->bindInt64(2, node.id) ||
            copyRefsRes.value->step() != SQLITE_DONE) {
            return {std::nullopt,
                    detail::makeSqliteError(db, "Failed to copy duplicate image refs")};
        }

        if (!node.isDeleted) {
            copyFtsRes.value->reset();
            if (!copyFtsRes.value->bindInt64(1, newId) ||
                !copyFtsRes.value->bindText(2, node.title) ||
                !copyFtsRes.value->bindInt64(3, newId) || copyFtsRes.value->step() != SQLITE_DONE) {
                return {std::nullopt,
                        detail::makeSqliteError(db, "Failed to copy duplicate FTS entry")};
            }
        }
    }

    if (auto res = tx.commit(); !res.ok()) {
        return {std::nullopt, res.error};
    }
    return {idMap.at(rootId), {}};
}

} // namespace ste
