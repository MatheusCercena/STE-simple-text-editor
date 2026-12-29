#pragma once

#include "utils/Types.h"

#include <QAbstractItemModel>

#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

namespace ste {

class NodeTreeModel : public QAbstractItemModel {
    Q_OBJECT

public:
    explicit NodeTreeModel(QObject* parent = nullptr);
    ~NodeTreeModel() override;

    void resetFromMetadata(std::vector<NodeMeta> nodes);
    NodeId nodeIdForIndex(const QModelIndex& index) const;
    QModelIndex indexForNodeId(NodeId id) const;
    bool wouldCreateCycle(NodeId sourceId, std::optional<NodeId> targetParentId) const;

    QModelIndex index(int row, int column,
                      const QModelIndex& parent = QModelIndex()) const override;
    QModelIndex parent(const QModelIndex& child) const override;
    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;

private:
    struct TreeNode {
        NodeMeta meta;
        TreeNode* parent = nullptr;
        int row = 0;
        std::vector<std::unique_ptr<TreeNode>> children;
    };

    const TreeNode* nodeFromIndex(const QModelIndex& index) const noexcept;

    std::unique_ptr<TreeNode> m_root;
    std::unordered_map<NodeId, TreeNode*> m_nodesById;
};

} // namespace ste
