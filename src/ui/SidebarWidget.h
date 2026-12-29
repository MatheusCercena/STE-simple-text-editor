#pragma once

#include "utils/Types.h"

#include <QModelIndex>
#include <QSplitter>
#include <QString>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

class QMenu;
class QPoint;
class QShortcut;
class QTreeView;
class QWidget;

namespace ste {

class NodeTreeModel;

/**
 * @brief Left sidebar panel combining the hierarchical node tree and heading index container.
 *
 * Owns the NodeTreeModel, sidebar QTreeView (with F2 rename, internal drag/drop, and zero
 * animations), context menu construction (FR-11), and expansion-state preservation across tree
 * metadata reloads.
 */
class SidebarWidget : public QSplitter {
    Q_OBJECT

public:
    using ConfirmationCallback =
        std::function<bool(const QString& title, const QString& message, bool isDestructive)>;

    explicit SidebarWidget(QWidget* parent = nullptr);

    NodeTreeModel* nodeTreeModel() const noexcept;
    QTreeView* treeView() const noexcept;
    QWidget* headingIndexContainer() const noexcept;

    void setConfirmationCallback(ConfirmationCallback callback);
    std::unique_ptr<QMenu> createContextMenu(const QModelIndex& index);

public slots:
    void expandAllNodes();
    void collapseAllNodes();
    void applyTreeNodesUpdate(std::vector<ste::NodeMeta> activeNodes,
                              std::optional<ste::NodeId> focusNodeId);

signals:
    void addSiblingRequested(ste::NodeId referenceNodeId);
    void addChildRequested(ste::NodeId parentNodeId);
    void renameNodeRequested(ste::NodeId id, const QString& newTitle);
    void duplicateNodeRequested(ste::NodeId id);
    void moveNodeRequested(ste::NodeId sourceId, std::optional<ste::NodeId> targetParentId,
                           int targetRow);
    void moveToTrashRequested(ste::NodeId id);
    void deletePermanentlyRequested(ste::NodeId id);

private slots:
    void showContextMenu(const QPoint& pos);
    void triggerRenameCurrentNode();

private:
    bool confirmAction(const QString& title, const QString& message, bool isDestructive);
    std::vector<NodeId> collectExpandedNodeIds() const;

    NodeTreeModel* m_nodeTreeModel = nullptr;
    QTreeView* m_treeView = nullptr;
    QWidget* m_headingIndexContainer = nullptr;
    QShortcut* m_renameShortcut = nullptr;
    ConfirmationCallback m_confirmationCallback;
};

} // namespace ste
