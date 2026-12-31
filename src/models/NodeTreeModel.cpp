#include "models/NodeTreeModel.h"

#include <QByteArray>
#include <QColor>
#include <QMimeData>

#include <algorithm>
#include <cstddef>
#include <utility>

namespace ste {

namespace {

const QString& nodeIdMimeTypeString() {
    static const QString kMime = QStringLiteral("application/x-ste-node-id");
    return kMime;
}

} // namespace

NodeTreeModel::NodeTreeModel(QObject* parent) : QAbstractItemModel(parent) {
    m_nodes.emplace_back(); // Index 0 = synthetic root.
}

NodeTreeModel::~NodeTreeModel() = default;

void NodeTreeModel::resetFromMetadata(std::vector<NodeMeta> nodes) {
    beginResetModel();

    m_nodes.clear();
    std::unordered_map<NodeId, int>{}.swap(m_nodeIndexById);

    m_nodes.reserve(nodes.size() + 1);
    m_nodes.emplace_back(); // Index 0 = synthetic root.
    if (!nodes.empty()) {
        m_nodeIndexById.reserve(nodes.size());
    }

    for (auto& meta : nodes) {
        if (meta.isDeleted) {
            continue;
        }
        if (m_nodeIndexById.contains(meta.id)) {
            continue;
        }
        const int idx = static_cast<int>(m_nodes.size());
        m_nodes.emplace_back();
        m_nodes.back().meta = std::move(meta);
        m_nodeIndexById.emplace(m_nodes.back().meta.id, idx);
    }

    auto createsLinkCycle = [this](int childIdx, int candidateParentIdx) {
        int current = candidateParentIdx;
        while (current > 0) {
            if (current == childIdx) {
                return true;
            }
            current = m_nodes[static_cast<std::size_t>(current)].parentIndex;
        }
        return false;
    };

    const int nodeCount = static_cast<int>(m_nodes.size());
    for (int idx = 1; idx < nodeCount; ++idx) {
        int targetParent = 0;
        const std::optional<NodeId> parentId = m_nodes[static_cast<std::size_t>(idx)].meta.parentId;
        if (parentId.has_value()) {
            const auto it = m_nodeIndexById.find(*parentId);
            if (it != m_nodeIndexById.end() && !createsLinkCycle(idx, it->second)) {
                targetParent = it->second;
            }
        }
        m_nodes[static_cast<std::size_t>(idx)].parentIndex = targetParent;
        m_nodes[static_cast<std::size_t>(targetParent)].children.push_back(idx);
    }

    // Sort children iteratively (sortOrder ascending, id ascending tie-breaker)
    // and cache each child's row index for O(1) parent() and indexForNodeId().
    std::vector<int> stack;
    stack.push_back(0);
    while (!stack.empty()) {
        const int currentIdx = stack.back();
        stack.pop_back();

        auto& children = m_nodes[static_cast<std::size_t>(currentIdx)].children;
        std::sort(children.begin(), children.end(), [this](int lhsIdx, int rhsIdx) {
            const NodeMeta& lhs = m_nodes[static_cast<std::size_t>(lhsIdx)].meta;
            const NodeMeta& rhs = m_nodes[static_cast<std::size_t>(rhsIdx)].meta;
            if (lhs.sortOrder != rhs.sortOrder) {
                return lhs.sortOrder < rhs.sortOrder;
            }
            return lhs.id < rhs.id;
        });
        children.shrink_to_fit();

        for (std::size_t i = 0; i < children.size(); ++i) {
            const int childIdx = children[i];
            TreeNode& childNode = m_nodes[static_cast<std::size_t>(childIdx)];
            childNode.row = static_cast<int>(i);
            if (!childNode.children.empty()) {
                stack.push_back(childIdx);
            }
        }
    }

    m_nodes.shrink_to_fit();
    endResetModel();
}

NodeId NodeTreeModel::nodeIdForIndex(const QModelIndex& index) const {
    if (!index.isValid() || index.model() != this) {
        return 0;
    }
    const int idx = nodeIndexFromIndex(index);
    return (idx > 0) ? m_nodes[static_cast<std::size_t>(idx)].meta.id : 0;
}

QModelIndex NodeTreeModel::indexForNodeId(NodeId id) const {
    const int idx = findNodeIndexById(id);
    if (idx <= 0) {
        return {};
    }
    return createIndex(m_nodes[static_cast<std::size_t>(idx)].row, 0, static_cast<quintptr>(idx));
}

QString NodeTreeModel::titleForNodeId(NodeId id) const {
    const int idx = findNodeIndexById(id);
    return (idx > 0) ? m_nodes[static_cast<std::size_t>(idx)].meta.title : QString();
}

bool NodeTreeModel::wouldCreateCycle(NodeId sourceId, std::optional<NodeId> targetParentId) const {
    if (!targetParentId.has_value()) {
        return false;
    }
    if (*targetParentId == sourceId) {
        return true;
    }

    const int sourceIdx = findNodeIndexById(sourceId);
    const int targetIdx = findNodeIndexById(*targetParentId);
    if (sourceIdx <= 0 || targetIdx <= 0) {
        return false;
    }

    int current = targetIdx;
    while (current > 0) {
        if (current == sourceIdx) {
            return true;
        }
        current = m_nodes[static_cast<std::size_t>(current)].parentIndex;
    }
    return false;
}

bool NodeTreeModel::canMoveLevelUp(NodeId id) const {
    const int idx = findNodeIndexById(id);
    return idx > 0 && m_nodes[static_cast<std::size_t>(idx)].parentIndex > 0;
}

bool NodeTreeModel::canMoveLevelDown(NodeId id) const {
    const int idx = findNodeIndexById(id);
    return idx > 0 && m_nodes[static_cast<std::size_t>(idx)].parentIndex >= 0 &&
           m_nodes[static_cast<std::size_t>(idx)].row > 0;
}

std::optional<NodeTreeModel::MoveTarget> NodeTreeModel::moveLevelUpTarget(NodeId id) const {
    if (!canMoveLevelUp(id)) {
        return std::nullopt;
    }
    const int idx = findNodeIndexById(id);
    const int parentIdx = m_nodes[static_cast<std::size_t>(idx)].parentIndex;
    const TreeNode& parentNode = m_nodes[static_cast<std::size_t>(parentIdx)];
    const int grandParentIdx = parentNode.parentIndex;

    std::optional<NodeId> targetParentId;
    if (grandParentIdx > 0) {
        targetParentId = m_nodes[static_cast<std::size_t>(grandParentIdx)].meta.id;
    }
    return MoveTarget{targetParentId, parentNode.row + 1};
}

std::optional<NodeTreeModel::MoveTarget> NodeTreeModel::moveLevelDownTarget(NodeId id) const {
    if (!canMoveLevelDown(id)) {
        return std::nullopt;
    }
    const int idx = findNodeIndexById(id);
    const TreeNode& node = m_nodes[static_cast<std::size_t>(idx)];
    const TreeNode& parentNode = m_nodes[static_cast<std::size_t>(node.parentIndex)];
    const auto prevRow = static_cast<std::size_t>(node.row - 1);
    const TreeNode& prevSibling = m_nodes[static_cast<std::size_t>(parentNode.children[prevRow])];
    return MoveTarget{prevSibling.meta.id, static_cast<int>(prevSibling.children.size())};
}

QModelIndex NodeTreeModel::index(int row, int column, const QModelIndex& parent) const {
    if (!hasIndex(row, column, parent)) {
        return {};
    }
    const int parentIdx = nodeIndexFromIndex(parent);
    if (parentIdx < 0) {
        return {};
    }
    const auto& children = m_nodes[static_cast<std::size_t>(parentIdx)].children;
    const auto childPos = static_cast<std::size_t>(row);
    if (childPos >= children.size()) {
        return {};
    }
    const int childIdx = children[childPos];
    return createIndex(row, column, static_cast<quintptr>(childIdx));
}

QModelIndex NodeTreeModel::parent(const QModelIndex& child) const {
    if (!child.isValid()) {
        return {};
    }
    const int childIdx = nodeIndexFromIndex(child);
    if (childIdx <= 0) {
        return {};
    }
    const int parentIdx = m_nodes[static_cast<std::size_t>(childIdx)].parentIndex;
    if (parentIdx <= 0) {
        return {};
    }
    return createIndex(m_nodes[static_cast<std::size_t>(parentIdx)].row, 0,
                       static_cast<quintptr>(parentIdx));
}

int NodeTreeModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid() && parent.column() != 0) {
        return 0;
    }
    const int parentIdx = nodeIndexFromIndex(parent);
    if (parentIdx < 0) {
        return 0;
    }
    return static_cast<int>(m_nodes[static_cast<std::size_t>(parentIdx)].children.size());
}

int NodeTreeModel::columnCount(const QModelIndex& parent) const {
    if (parent.isValid() && parent.column() != 0) {
        return 0;
    }
    return 1;
}

void NodeTreeModel::setCutNodeId(NodeId id) {
    if (m_cutNodeId == id) {
        return;
    }
    const NodeId oldId = m_cutNodeId;
    m_cutNodeId = id;
    if (oldId != 0) {
        const QModelIndex oldIdx = indexForNodeId(oldId);
        if (oldIdx.isValid()) {
            emit dataChanged(oldIdx, oldIdx, {Qt::ForegroundRole});
        }
    }
    if (m_cutNodeId != 0) {
        const QModelIndex newIdx = indexForNodeId(m_cutNodeId);
        if (newIdx.isValid()) {
            emit dataChanged(newIdx, newIdx, {Qt::ForegroundRole});
        }
    }
}

QVariant NodeTreeModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.column() != 0) {
        return {};
    }
    const int idx = nodeIndexFromIndex(index);
    if (idx <= 0) {
        return {};
    }
    if (role == Qt::DisplayRole || role == Qt::EditRole) {
        return m_nodes[static_cast<std::size_t>(idx)].meta.title;
    }
    if (role == Qt::ForegroundRole && m_cutNodeId != 0 &&
        m_nodes[static_cast<std::size_t>(idx)].meta.id == m_cutNodeId) {
        return QColor{0x88, 0x88, 0x88};
    }
    return {};
}

bool NodeTreeModel::setData(const QModelIndex& index, const QVariant& value, int role) {
    if (!index.isValid() || index.column() != 0 || role != Qt::EditRole || index.model() != this) {
        return false;
    }
    const int idx = nodeIndexFromIndex(index);
    if (idx <= 0) {
        return false;
    }
    TreeNode& node = m_nodes[static_cast<std::size_t>(idx)];
    if (node.meta.id == 0) {
        return false;
    }

    const QString trimmed = value.toString().trimmed();
    if (trimmed.isEmpty() || trimmed == node.meta.title) {
        return false;
    }

    node.meta.title = trimmed;
    emit dataChanged(index, index, {Qt::DisplayRole, Qt::EditRole});
    emit nodeRenameRequested(node.meta.id, trimmed);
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
    return {nodeIdMimeTypeString()};
}

QMimeData* NodeTreeModel::mimeData(const QModelIndexList& indexes) const {
    for (const QModelIndex& idx : indexes) {
        if (!idx.isValid() || idx.column() != 0) {
            continue;
        }
        const NodeId id = nodeIdForIndex(idx);
        if (id != 0) {
            auto* data = new QMimeData();
            data->setData(nodeIdMimeTypeString(), QByteArray::number(static_cast<qlonglong>(id)));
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

int NodeTreeModel::nodeIndexFromIndex(const QModelIndex& index) const noexcept {
    if (!index.isValid()) {
        return m_nodes.empty() ? -1 : 0;
    }
    const auto raw = static_cast<std::size_t>(index.internalId());
    if (raw == 0 || raw >= m_nodes.size()) {
        return -1;
    }
    return static_cast<int>(raw);
}

int NodeTreeModel::findNodeIndexById(NodeId id) const noexcept {
    const auto it = m_nodeIndexById.find(id);
    if (it == m_nodeIndexById.end()) {
        return -1;
    }
    return it->second;
}

std::optional<NodeId> NodeTreeModel::decodeNodeId(const QMimeData* data) const {
    if (data == nullptr) {
        return std::nullopt;
    }
    const QString& mimeType = nodeIdMimeTypeString();
    if (!data->hasFormat(mimeType)) {
        return std::nullopt;
    }
    bool ok = false;
    const qlonglong parsed = data->data(mimeType).trimmed().toLongLong(&ok);
    if (!ok || parsed <= 0) {
        return std::nullopt;
    }
    const auto id = static_cast<NodeId>(parsed);
    if (!m_nodeIndexById.contains(id)) {
        return std::nullopt;
    }
    return id;
}

} // namespace ste
