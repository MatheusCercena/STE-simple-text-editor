#pragma once

#include "utils/Types.h"

#include <QAbstractItemModel>
#include <QString>
#include <QStringList>

#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

class QMimeData;

namespace ste {

class NodeTreeModel : public QAbstractItemModel {
    Q_OBJECT

public:
    static constexpr const char* kNodeIdMimeType = "application/x-ste-node-id";

    struct MoveTarget {
        std::optional<NodeId> parentId;
        int row = 0;
    };

    explicit NodeTreeModel(QObject* parent = nullptr);
    ~NodeTreeModel() override;

    void resetFromMetadata(std::vector<NodeMeta> nodes);
    NodeId nodeIdForIndex(const QModelIndex& index) const;
    QModelIndex indexForNodeId(NodeId id) const;
    QString titleForNodeId(NodeId id) const;
    bool wouldCreateCycle(NodeId sourceId, std::optional<NodeId> targetParentId) const;
    bool canMoveLevelUp(NodeId id) const;
    bool canMoveLevelDown(NodeId id) const;
    std::optional<MoveTarget> moveLevelUpTarget(NodeId id) const;
    std::optional<MoveTarget> moveLevelDownTarget(NodeId id) const;
    void setCutNodeId(NodeId id);
    NodeId cutNodeId() const noexcept { return m_cutNodeId; }

    QModelIndex index(int row, int column,
                      const QModelIndex& parent = QModelIndex()) const override;
    QModelIndex parent(const QModelIndex& child) const override;
    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    Qt::DropActions supportedDropActions() const override;
    Qt::DropActions supportedDragActions() const override;
    QStringList mimeTypes() const override;
    QMimeData* mimeData(const QModelIndexList& indexes) const override;
    bool canDropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column,
                         const QModelIndex& parent) const override;
    bool dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column,
                      const QModelIndex& parent) override;

signals:
    void nodeMoveRequested(ste::NodeId sourceId, std::optional<ste::NodeId> targetParentId,
                           int targetRow);
    void nodeRenameRequested(ste::NodeId id, const QString& newTitle);

private:
    struct TreeNode {
        NodeMeta meta;
        std::vector<int> children;
        int parentIndex = -1;
        int row = 0;
    };

    int nodeIndexFromIndex(const QModelIndex& index) const noexcept;
    int findNodeIndexById(NodeId id) const noexcept;
    std::optional<NodeId> decodeNodeId(const QMimeData* data) const;

    // Contiguous node pool; index 0 is always the synthetic root node.
    std::vector<TreeNode> m_nodes;
    std::unordered_map<NodeId, int> m_nodeIndexById;
    NodeId m_cutNodeId = 0;
};

} // namespace ste
