#pragma once

#include "models/HeadingIndex.h"
#include "utils/Types.h"

#include <QModelIndex>
#include <QPointer>
#include <QSplitter>
#include <QString>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

class QLabel;
class QListWidget;
class QListWidgetItem;
class QMenu;
class QPoint;
class QShortcut;
class QTextDocument;
class QTimer;
class QTreeView;
class QWidget;

namespace ste {

class NodeTreeModel;

/**
 * @brief Left sidebar panel combining the hierarchical node tree and heading index container.
 *
 * Owns the NodeTreeModel, sidebar QTreeView (with F2 rename, internal drag/drop, and zero
 * animations), debounced HeadingIndex list view (FR-17), context menu construction (FR-11),
 * and expansion-state preservation across tree metadata reloads.
 */
class SidebarWidget : public QSplitter {
    Q_OBJECT

public:
    static constexpr int kHeadingRebuildDebounceMs = 300;
    static constexpr int kHeadingBlockNumberRole = Qt::UserRole;
    static constexpr int kHeadingLevelRole = Qt::UserRole + 1;

    using ConfirmationCallback =
        std::function<bool(const QString& title, const QString& message, bool isDestructive)>;

    explicit SidebarWidget(QWidget* parent = nullptr);

    NodeTreeModel* nodeTreeModel() const noexcept;
    QTreeView* treeView() const noexcept;
    QWidget* headingIndexContainer() const noexcept;
    QListWidget* headingListWidget() const noexcept;
    const HeadingIndex& headingIndex() const noexcept;

    void setConfirmationCallback(ConfirmationCallback callback);
    std::unique_ptr<QMenu> createContextMenu(const QModelIndex& index);

    // Node clipboard operations (FR-11).
    enum class NodeClipboardMode {
        None,
        Copy,
        Cut,
    };

    void copyNodeToClipboard(NodeId id);
    void cutNodeToClipboard(NodeId id);
    bool canPasteNodeInto(std::optional<NodeId> targetParentId) const;
    void pasteNodeInto(std::optional<NodeId> targetParentId);
    void clearNodeClipboard();
    NodeClipboardMode nodeClipboardMode() const noexcept { return m_clipboardMode; }
    NodeId nodeClipboardId() const noexcept { return m_clipboardNodeId; }

public slots:
    void expandAllNodes();
    void collapseAllNodes();
    void applyTreeNodesUpdate(std::vector<ste::NodeMeta> activeNodes,
                              std::optional<ste::NodeId> focusNodeId);
    void scheduleHeadingIndexRebuild(const QTextDocument* doc);
    void rebuildHeadingIndexNow(const QTextDocument* doc);
    void clearHeadingIndex();

signals:
    void addSiblingRequested(ste::NodeId referenceNodeId);
    void addChildRequested(ste::NodeId parentNodeId);
    void renameNodeRequested(ste::NodeId id, const QString& newTitle);
    void duplicateNodeRequested(ste::NodeId id);
    void copyNodeToParentRequested(ste::NodeId sourceId, std::optional<ste::NodeId> targetParentId,
                                   int targetRow);
    void moveNodeRequested(ste::NodeId sourceId, std::optional<ste::NodeId> targetParentId,
                           int targetRow);
    void moveToTrashRequested(ste::NodeId id);
    void deletePermanentlyRequested(ste::NodeId id);
    void headingActivated(int blockNumber);

private slots:
    void showContextMenu(const QPoint& pos);
    void triggerRenameCurrentNode();
    void onTreeNodeDoubleClicked(const QModelIndex& index);
    void onHeadingDebounceTimeout();
    void onHeadingItemClicked(QListWidgetItem* item);
    void onHeadingItemActivated(QListWidgetItem* item);

private:
    bool confirmAction(const QString& title, const QString& message, bool isDestructive);
    std::vector<NodeId> collectExpandedNodeIds() const;
    void syncHeadingListWidget();

    NodeTreeModel* m_nodeTreeModel = nullptr;
    QTreeView* m_treeView = nullptr;
    QWidget* m_headingIndexContainer = nullptr;
    QLabel* m_headingHeaderLabel = nullptr;
    QLabel* m_headingEmptyLabel = nullptr;
    QListWidget* m_headingListWidget = nullptr;
    QTimer* m_headingDebounceTimer = nullptr;
    QPointer<const QTextDocument> m_pendingHeadingDocument;
    HeadingIndex m_headingIndex;
    bool m_suppressNextHeadingActivate = false;
    QShortcut* m_renameShortcut = nullptr;
    QShortcut* m_copyNodeShortcut = nullptr;
    QShortcut* m_cutNodeShortcut = nullptr;
    QShortcut* m_pasteNodeShortcut = nullptr;
    NodeClipboardMode m_clipboardMode = NodeClipboardMode::None;
    NodeId m_clipboardNodeId = 0;
    ConfirmationCallback m_confirmationCallback;
};

} // namespace ste
