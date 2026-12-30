#include "persistence/DatabaseRepository.h"
#include "persistence/DatabaseRepository_Internal.h"

namespace ste {

Result<ImageId> DatabaseRepository::storeImage(NodeId nodeId, const EncodedImage& img,
                                               bool enableDedup) {
    QString err;
    sqlite3* db = detail::requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }
    if (img.webpBlob.isEmpty()) {
        return {std::nullopt, QStringLiteral("Image BLOB cannot be empty")};
    }
    if (img.width <= 0 || img.height <= 0) {
        return {std::nullopt, QStringLiteral("Image dimensions must be positive")};
    }

    detail::Transaction tx(db);
    if (auto res = tx.begin(); !res.ok()) {
        return {std::nullopt, res.error};
    }

    if (auto metaRes = detail::fetchNodeMeta(db, nodeId); !metaRes.ok()) {
        return {std::nullopt, metaRes.error};
    }

    std::optional<ImageId> imageId;
    if (enableDedup && !img.sha256.isEmpty()) {
        auto lookupRes = detail::SqliteStmt::prepare(
            db, "SELECT id FROM node_images WHERE sha256_hash = ? LIMIT 1;",
            "Failed to prepare image dedup lookup");
        if (!lookupRes.ok()) {
            return {std::nullopt, lookupRes.error};
        }
        if (!lookupRes.value->bindBlob(1, img.sha256)) {
            return {std::nullopt, detail::makeSqliteError(db, "Failed to bind SHA-256 hash")};
        }
        const int rc = lookupRes.value->step();
        if (rc == SQLITE_ROW) {
            imageId = lookupRes.value->columnInt64(0);
        } else if (rc != SQLITE_DONE) {
            return {std::nullopt,
                    detail::makeSqliteError(db, "Failed to check existing image hash")};
        }
    }

    if (!imageId.has_value()) {
        auto insertRes = detail::SqliteStmt::prepare(
            db,
            "INSERT INTO node_images (sha256_hash, webp_blob, width, height, byte_size, "
            "created_at) VALUES (?, ?, ?, ?, ?, ?);",
            "Failed to prepare image insert");
        if (!insertRes.ok()) {
            return {std::nullopt, insertRes.error};
        }

        detail::SqliteStmt& insert = *insertRes.value;
        const bool hashBound =
            img.sha256.isEmpty() ? insert.bindNull(1) : insert.bindBlob(1, img.sha256);
        if (!hashBound || !insert.bindBlob(2, img.webpBlob) || !insert.bindInt(3, img.width) ||
            !insert.bindInt(4, img.height) ||
            !insert.bindInt64(5, static_cast<std::int64_t>(img.webpBlob.size())) ||
            !insert.bindInt64(6, detail::currentUtcSeconds())) {
            return {std::nullopt,
                    detail::makeSqliteError(db, "Failed to bind image insert parameters")};
        }
        if (insert.step() != SQLITE_DONE) {
            return {std::nullopt, detail::makeSqliteError(db, "Failed to insert image BLOB")};
        }
        imageId = static_cast<ImageId>(sqlite3_last_insert_rowid(db));
    }

    auto refRes = detail::SqliteStmt::prepare(
        db, "INSERT OR IGNORE INTO node_image_refs (node_id, image_id) VALUES (?, ?);",
        "Failed to prepare image ref insert");
    if (!refRes.ok()) {
        return {std::nullopt, refRes.error};
    }
    if (!refRes.value->bindInt64(1, nodeId) || !refRes.value->bindInt64(2, *imageId) ||
        refRes.value->step() != SQLITE_DONE) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to insert image reference")};
    }

    if (auto res = tx.commit(); !res.ok()) {
        return {std::nullopt, res.error};
    }
    return {*imageId, {}};
}

Result<QByteArray> DatabaseRepository::loadImageBlob(ImageId imageId) {
    QString err;
    sqlite3* db = detail::requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    auto stmtRes =
        detail::SqliteStmt::prepare(db, "SELECT webp_blob FROM node_images WHERE id = ?;",
                                    "Failed to prepare image blob lookup");
    if (!stmtRes.ok()) {
        return {std::nullopt, stmtRes.error};
    }

    detail::SqliteStmt& stmt = *stmtRes.value;
    if (!stmt.bindInt64(1, imageId)) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to bind image id")};
    }

    const int rc = stmt.step();
    if (rc == SQLITE_DONE) {
        return {std::nullopt, QStringLiteral("Image not found")};
    }
    if (rc != SQLITE_ROW) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to load image blob")};
    }
    return {stmt.columnBlob(0), {}};
}

Result<bool> DatabaseRepository::syncNodeImageRefs(NodeId nodeId,
                                                   const std::vector<ImageId>& referencedIds,
                                                   bool pruneUnreferenced) {
    QString err;
    sqlite3* db = detail::requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    detail::Transaction tx(db);
    if (auto res = tx.begin(); !res.ok()) {
        return res;
    }

    if (auto metaRes = detail::fetchNodeMeta(db, nodeId); !metaRes.ok()) {
        return {std::nullopt, metaRes.error};
    }

    if (pruneUnreferenced) {
        auto deleteRefsRes =
            detail::SqliteStmt::prepare(db, "DELETE FROM node_image_refs WHERE node_id = ?;",
                                        "Failed to prepare image refs clear");
        if (!deleteRefsRes.ok()) {
            return {std::nullopt, deleteRefsRes.error};
        }
        if (!deleteRefsRes.value->bindInt64(1, nodeId) ||
            deleteRefsRes.value->step() != SQLITE_DONE) {
            return {std::nullopt, detail::makeSqliteError(db, "Failed to clear node image refs")};
        }
    }

    auto insertRefRes =
        detail::SqliteStmt::prepare(db,
                                    "INSERT OR IGNORE INTO node_image_refs (node_id, image_id) "
                                    "SELECT ?, id FROM node_images WHERE id = ?;",
                                    "Failed to prepare image ref sync insert");
    if (!insertRefRes.ok()) {
        return {std::nullopt, insertRefRes.error};
    }

    detail::SqliteStmt& insertRef = *insertRefRes.value;
    for (const ImageId imageId : referencedIds) {
        insertRef.reset();
        if (!insertRef.bindInt64(1, nodeId) || !insertRef.bindInt64(2, imageId) ||
            insertRef.step() != SQLITE_DONE) {
            return {std::nullopt, detail::makeSqliteError(db, "Failed to insert synced image ref")};
        }
    }

    if (pruneUnreferenced) {
        if (auto res = detail::cleanupOrphanImages(db); !res.ok()) {
            return res;
        }
    }

    return tx.commit();
}

} // namespace ste
