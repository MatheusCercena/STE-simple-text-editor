#pragma once

#include "utils/Types.h"

#include <QMainWindow>
#include <QMetaObject>
#include <QModelIndex>
#include <QPointer>
#include <QString>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

class QAction;
class QCloseEvent;
class QEvent;
class QMenu;
class QPoint;
class QShortcut;
class QSplitter;
class QTreeView;
class QWidget;

namespace ste {

class DatabaseWorker;
class NodeTreeModel;
class TrashDialog;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    using ConfirmationCallback =
        std::function<bool(const QString& title, const QString& message, bool isDestructive)>;

    explicit MainWindow(QWidget* parent = nullptr);

    NodeTreeModel* nodeTreeModel() const noexcept;
    QTreeView* sidebarTreeView() const noexcept;
    QAction* openTrashAction() const noexcept;
    TrashDialog* trashDialog() const noexcept;

    void bindDatabaseWorker(DatabaseWorker* worker);
    void setConfirmationCallback(ConfirmationCallback callback);
    std::unique_ptr<QMenu> createSidebarContextMenu(const QModelIndex& index);

public slots:
    void expandAllNodes();
    void collapseAllNodes();
    void openTrashDialog();

signals:
    void addSiblingRequested(ste::NodeId referenceNodeId);
    void addChildRequested(ste::NodeId parentNodeId);
    void renameNodeRequested(ste::NodeId id, const QString& newTitle);
    void duplicateNodeRequested(ste::NodeId id);
    void moveNodeRequested(ste::NodeId sourceId, std::optional<ste::NodeId> targetParentId,
                           int targetRow);
    void moveToTrashRequested(ste::NodeId id);
    void deletePermanentlyRequested(ste::NodeId id);
    void databaseErrorOccurred(const QString& operation, const QString& error);

protected:
    void changeEvent(QEvent* event) override; // NFR-17: light hibernation on minimize
    void closeEvent(QCloseEvent* event) override;

private slots:
    void showSidebarContextMenu(const QPoint& pos);
    void triggerRenameCurrentNode();

private:
    bool confirmAction(const QString& title, const QString& message, bool isDestructive);
    std::vector<NodeId> collectExpandedNodeIds() const;
    void applyTreeNodesUpdate(std::vector<NodeMeta> activeNodes, std::optional<NodeId> focusNodeId);
    void handleWorkerOperationFailed(const QString& operation, const QString& error);

    QSplitter* m_splitter = nullptr;
    NodeTreeModel* m_nodeTreeModel = nullptr;
    QTreeView* m_sidebarTreeView = nullptr;
    QWidget* m_editorPlaceholder = nullptr;
    QShortcut* m_renameShortcut = nullptr;
    QAction* m_openTrashAction = nullptr;
    TrashDialog* m_trashDialog = nullptr;
    QPointer<DatabaseWorker> m_databaseWorker;
    std::vector<QMetaObject::Connection> m_workerConnections;
    ConfirmationCallback m_confirmationCallback;
};

} // namespace ste
