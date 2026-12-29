#include "models/NodeTreeModel.h"

#include <QByteArray>
#include <QMimeData>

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

QString NodeTreeModel::titleForNodeId(NodeId id) const {
    const TreeNode* node = findNodeById(id);
    return node != nullptr ? node->meta.title : QString();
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

bool NodeTreeModel::canMoveLevelUp(NodeId id) const {
    const TreeNode* node = findNodeById(id);
    return node != nullptr && node->parent != nullptr && node->parent != m_root.get();
}

bool NodeTreeModel::canMoveLevelDown(NodeId id) const {
    const TreeNode* node = findNodeById(id);
    return node != nullptr && node->parent != nullptr && node->row > 0;
}

std::optional<NodeTreeModel::MoveTarget> NodeTreeModel::moveLevelUpTarget(NodeId id) const {
    if (!canMoveLevelUp(id)) {
        return std::nullopt;
    }
    const TreeNode* node = findNodeById(id);
    const TreeNode* parentNode = node->parent;
    const TreeNode* grandParent = parentNode->parent;

    std::optional<NodeId> targetParentId;
    if (grandParent != nullptr && grandParent != m_root.get()) {
        targetParentId = grandParent->meta.id;
    }
    return MoveTarget{targetParentId, parentNode->row + 1};
}

std::optional<NodeTreeModel::MoveTarget> NodeTreeModel::moveLevelDownTarget(NodeId id) const {
    if (!canMoveLevelDown(id)) {
        return std::nullopt;
    }
    const TreeNode* node = findNodeById(id);
    const auto prevIndex = static_cast<std::size_t>(node->row - 1);
    const TreeNode* prevSibling = node->parent->children[prevIndex].get();
    return MoveTarget{prevSibling->meta.id, static_cast<int>(prevSibling->children.size())};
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

bool NodeTreeModel::setData(const QModelIndex& index, const QVariant& value, int role) {
    if (!index.isValid() || index.column() != 0 || role != Qt::EditRole || index.model() != this) {
        return false;
    }
    auto* node = static_cast<TreeNode*>(index.internalPointer());
    if (node == nullptr || node->meta.id == 0) {
        return false;
    }

    const QString trimmed = value.toString().trimmed();
    if (trimmed.isEmpty() || trimmed == node->meta.title) {
        return false;
    }

    node->meta.title = trimmed;
    emit dataChanged(index, index, {Qt::DisplayRole, Qt::EditRole});
    emit nodeRenameRequested(node->meta.id, trimmed);
    return true;
}

Qt::ItemFlags NodeTreeModel::flags(const QModelIndex& index) const {
    if (!index.isValid()) {
        return Qt::ItemIsDropEnabled;
    }
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable | Qt::ItemIsDragEnabled |
           Qt::ItemIsDropEnabled;
}

Qt::DropActions NodeTreeModel::supportedDropActions() const {
    return Qt::MoveAction;
}

Qt::DropActions NodeTreeModel::supportedDragActions() const {
    return Qt::MoveAction;
}

QStringList NodeTreeModel::mimeTypes() const {
    return {QString::fromLatin1(kNodeIdMimeType)};
}

QMimeData* NodeTreeModel::mimeData(const QModelIndexList& indexes) const {
    for (const QModelIndex& idx : indexes) {
        if (!idx.isValid() || idx.column() != 0) {
            continue;
        }
        const NodeId id = nodeIdForIndex(idx);
        if (id != 0) {
            auto* data = new QMimeData();
            data->setData(QString::fromLatin1(kNodeIdMimeType),
                          QByteArray::number(static_cast<qlonglong>(id)));
            return data;
        }
    }
    return nullptr;
}

bool NodeTreeModel::canDropMimeData(const QMimeData* data, Qt::DropAction action, int row,
                                    int column, const QModelIndex& parent) const {
    if (action != Qt::MoveAction || column > 0) {
        return false;
    }
    if (parent.isValid() && (parent.model() != this || parent.column() != 0)) {
        return false;
    }

    const std::optional<NodeId> sourceId = decodeNodeId(data);
    if (!sourceId.has_value()) {
        return false;
    }

    std::optional<NodeId> targetParentId;
    if (parent.isValid()) {
        const NodeId parentId = nodeIdForIndex(parent);
        if (parentId == 0) {
            return false;
        }
        targetParentId = parentId;
    }

    if (wouldCreateCycle(*sourceId, targetParentId)) {
        return false;
    }

    if (row >= 0 && row > rowCount(parent)) {
        return false;
    }

    return true;
}

bool NodeTreeModel::dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column,
                                 const QModelIndex& parent) {
    if (!canDropMimeData(data, action, row, column, parent)) {
        return false;
    }

    const std::optional<NodeId> sourceId = decodeNodeId(data);
    if (!sourceId.has_value()) {
        return false;
    }

    std::optional<NodeId> targetParentId;
    if (parent.isValid()) {
        targetParentId = nodeIdForIndex(parent);
    }

    const int targetRow = (row >= 0) ? row : rowCount(parent);
    emit nodeMoveRequested(*sourceId, targetParentId, targetRow);
    return true;
}

const NodeTreeModel::TreeNode*
NodeTreeModel::nodeFromIndex(const QModelIndex& index) const noexcept {
    if (!index.isValid()) {
        return m_root.get();
    }
    return static_cast<const TreeNode*>(index.internalPointer());
}

const NodeTreeModel::TreeNode* NodeTreeModel::findNodeById(NodeId id) const noexcept {
    const auto it = m_nodesById.find(id);
    if (it == m_nodesById.end()) {
        return nullptr;
    }
    return it->second;
}

std::optional<NodeId> NodeTreeModel::decodeNodeId(const QMimeData* data) const {
    if (data == nullptr) {
        return std::nullopt;
    }
    const QString mimeType = QString::fromLatin1(kNodeIdMimeType);
    if (!data->hasFormat(mimeType)) {
        return std::nullopt;
    }
    bool ok = false;
    const qlonglong parsed = data->data(mimeType).trimmed().toLongLong(&ok);
    if (!ok || parsed <= 0) {
        return std::nullopt;
    }
    const auto id = static_cast<NodeId>(parsed);
    if (!m_nodesById.contains(id)) {
        return std::nullopt;
    }
    return id;
}

} // namespace ste
