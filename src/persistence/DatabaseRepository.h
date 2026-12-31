#pragma once

#include "utils/Types.h"

#include <QByteArray>
#include <QString>

#include <cstdint>
#include <optional>
#include <vector>

namespace ste {

class SqliteConnection;

// Domain SQL operations (synchronous, executed inside DatabaseWorker thread).
class DatabaseRepository {
public:
    explicit DatabaseRepository(SqliteConnection& conn);

    Result<bool> initializeSchema();
    Result<std::vector<NodeMeta>> loadAllActiveNodes();
    Result<std::vector<NodeMeta>> loadTrashNodes();
    Result<NodeContent> loadNodeContent(NodeId id);

    Result<NodeId> createNode(std::optional<NodeId> parentId, int sortOrder, const QString& title);
    Result<bool> saveNodeContent(NodeId id, const QString& html, const QString& plainText);
    Result<bool> renameNode(NodeId id, const QString& newTitle);
    Result<bool> reparentAndReorderNode(NodeId id, std::optional<NodeId> newParentId, int newOrder);
    Result<NodeId> duplicateSubtree(NodeId rootId);
    Result<NodeId> copySubtree(NodeId rootId, std::optional<NodeId> targetParentId,
                               int targetOrder);

    Result<bool> moveToTrash(NodeId id, std::int64_t timestampUtc);
    Result<bool> restoreFromTrash(NodeId id);
    Result<bool> deletePermanently(NodeId id); // cleans node_image_refs and orphan BLOBs
    Result<int> purgeExpiredTrash(int retentionDays, std::int64_t nowUtc);

    Result<ImageId> storeImage(NodeId nodeId, const EncodedImage& img, bool enableDedup);
    Result<QByteArray> loadImageBlob(ImageId imageId);
    Result<bool> syncNodeImageRefs(NodeId nodeId, const std::vector<ImageId>& referencedIds,
                                   bool pruneUnreferenced = true);

    Result<std::vector<SearchHit>> searchFts(const QString& query);

private:
    SqliteConnection& m_conn;
};

} // namespace ste
