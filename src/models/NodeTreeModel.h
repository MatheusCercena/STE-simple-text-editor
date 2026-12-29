#pragma once

#include "utils/Types.h"

#include <QAbstractItemModel>

#include <optional>
#include <vector>

namespace ste {

class NodeTreeModel : public QAbstractItemModel {
    Q_OBJECT

public:
    explicit NodeTreeModel(QObject* parent = nullptr);

    void resetFromMetadata(std::vector<NodeMeta> nodes);
    NodeId nodeIdForIndex(const QModelIndex& index) const;
    QModelIndex indexForNodeId(NodeId id) const;
    bool wouldCreateCycle(NodeId sourceId, std::optional<NodeId> targetParentId) const;
};

} // namespace ste
