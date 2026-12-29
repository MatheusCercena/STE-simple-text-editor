#include "models/NodeTreeModel.h"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace ste {

NodeTreeModel::NodeTreeModel(QObject* parent)
    : QAbstractItemModel(parent), m_root(std::make_unique<TreeNode>()) {
}

NodeTreeModel::~NodeTreeModel() = default;

void NodeTreeModel::resetFromMetadata(std::vector<NodeMeta> nodes) {
    beginResetModel();

    m_nodesById.clear();
    m_root = std::make_unique<TreeNode>();

    std::vector<std::unique_ptr<TreeNode>> pool;
    pool.reserve(nodes.size());
    m_nodesById.reserve(nodes.size());

    for (auto& meta : nodes) {
        if (meta.isDeleted) {
            continue;
        }
        if (m_nodesById.contains(meta.id)) {
            continue;
        }
        auto treeNode = std::make_unique<TreeNode>();
        treeNode->meta = std::move(meta);
        m_nodesById.emplace(treeNode->meta.id, treeNode.get());
        pool.push_back(std::move(treeNode));
    }

    auto createsLinkCycle = [](const TreeNode* child, const TreeNode* candidateParent) {
        const TreeNode* current = candidateParent;
        while (current != nullptr) {
            if (current == child) {
                return true;
            }
            current = current->parent;
        }
        return false;
    };

    for (auto& node : pool) {
        TreeNode* targetParent = m_root.get();
        if (node->meta.parentId.has_value()) {
            const auto it = m_nodesById.find(*node->meta.parentId);
            if (it != m_nodesById.end() && !createsLinkCycle(node.get(), it->second)) {
                targetParent = it->second;
            }
        }
        node->parent = targetParent;
        targetParent->children.push_back(std::move(node));
    }

    // Sort children iteratively (sortOrder ascending, id ascending tie-breaker)
    // and cache each child's row index for O(1) parent() and indexForNodeId().
    std::vector<TreeNode*> stack;
    stack.push_back(m_root.get());
    while (!stack.empty()) {
        TreeNode* current = stack.back();
        stack.pop_back();

        auto& children = current->children;
        std::sort(children.begin(), children.end(),
                  [](const std::unique_ptr<TreeNode>& lhs, const std::unique_ptr<TreeNode>& rhs) {
                      if (lhs->meta.sortOrder != rhs->meta.sortOrder) {
                          return lhs->meta.sortOrder < rhs->meta.sortOrder;
                      }
                      return lhs->meta.id < rhs->meta.id;
                  });

        for (std::size_t i = 0; i < children.size(); ++i) {
            children[i]->row = static_cast<int>(i);
            if (!children[i]->children.empty()) {
                stack.push_back(children[i].get());
            }
        }
    }

    endResetModel();
}

NodeId NodeTreeModel::nodeIdForIndex(const QModelIndex& index) const {
    if (!index.isValid() || index.model() != this) {
        return 0;
    }
    const auto* node = static_cast<const TreeNode*>(index.internalPointer());
    return node != nullptr ? node->meta.id : 0;
}

QModelIndex NodeTreeModel::indexForNodeId(NodeId id) const {
    const auto it = m_nodesById.find(id);
    if (it == m_nodesById.end() || it->second == nullptr) {
        return {};
    }
    TreeNode* node = it->second;
    return createIndex(node->row, 0, node);
}

bool NodeTreeModel::wouldCreateCycle(NodeId sourceId, std::optional<NodeId> targetParentId) const {
    if (!targetParentId.has_value()) {
        return false;
    }
    if (*targetParentId == sourceId) {
        return true;
    }

    const auto sourceIt = m_nodesById.find(sourceId);
    const auto targetIt = m_nodesById.find(*targetParentId);
    if (sourceIt == m_nodesById.end() || targetIt == m_nodesById.end()) {
        return false;
    }

    const TreeNode* sourceNode = sourceIt->second;
    const TreeNode* current = targetIt->second;
    while (current != nullptr && current != m_root.get()) {
        if (current == sourceNode) {
            return true;
        }
        current = current->parent;
    }
    return false;
}

QModelIndex NodeTreeModel::index(int row, int column, const QModelIndex& parent) const {
    if (!hasIndex(row, column, parent)) {
        return {};
    }
    const TreeNode* parentNode = nodeFromIndex(parent);
    if (parentNode == nullptr) {
        return {};
    }
    const auto childIndex = static_cast<std::size_t>(row);
    if (childIndex >= parentNode->children.size()) {
        return {};
    }
    TreeNode* childNode = parentNode->children[childIndex].get();
    return createIndex(row, column, childNode);
}

QModelIndex NodeTreeModel::parent(const QModelIndex& child) const {
    if (!child.isValid()) {
        return {};
    }
    const auto* childNode = static_cast<const TreeNode*>(child.internalPointer());
    if (childNode == nullptr || childNode->parent == nullptr || childNode->parent == m_root.get()) {
        return {};
    }
    TreeNode* parentNode = childNode->parent;
    return createIndex(parentNode->row, 0, parentNode);
}

int NodeTreeModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid() && parent.column() != 0) {
        return 0;
    }
    const TreeNode* parentNode = nodeFromIndex(parent);
    if (parentNode == nullptr) {
        return 0;
    }
    return static_cast<int>(parentNode->children.size());
}

int NodeTreeModel::columnCount(const QModelIndex& parent) const {
    if (parent.isValid() && parent.column() != 0) {
        return 0;
    }
    return 1;
}

QVariant NodeTreeModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.column() != 0) {
        return {};
    }
    const auto* node = static_cast<const TreeNode*>(index.internalPointer());
    if (node == nullptr) {
        return {};
    }
    if (role == Qt::DisplayRole || role == Qt::EditRole) {
        return node->meta.title;
    }
    return {};
}

Qt::ItemFlags NodeTreeModel::flags(const QModelIndex& index) const {
    if (!index.isValid()) {
        return Qt::NoItemFlags;
    }
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

const NodeTreeModel::TreeNode*
NodeTreeModel::nodeFromIndex(const QModelIndex& index) const noexcept {
    if (!index.isValid()) {
        return m_root.get();
    }
    return static_cast<const TreeNode*>(index.internalPointer());
}

} // namespace ste
