#pragma once

#include "utils/Types.h"

#include <QMainWindow>
#include <QModelIndex>
#include <QString>

#include <functional>
#include <memory>
#include <optional>

class QCloseEvent;
class QEvent;
class QMenu;
class QPoint;
class QShortcut;
class QSplitter;
class QTreeView;
class QWidget;

namespace ste {

class NodeTreeModel;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    using ConfirmationCallback =
        std::function<bool(const QString& title, const QString& message, bool isDestructive)>;

    explicit MainWindow(QWidget* parent = nullptr);

    NodeTreeModel* nodeTreeModel() const noexcept;
    QTreeView* sidebarTreeView() const noexcept;

    void setConfirmationCallback(ConfirmationCallback callback);
    std::unique_ptr<QMenu> createSidebarContextMenu(const QModelIndex& index);

public slots:
    void expandAllNodes();
    void collapseAllNodes();

signals:
    void addSiblingRequested(ste::NodeId referenceNodeId);
    void addChildRequested(ste::NodeId parentNodeId);
    void renameNodeRequested(ste::NodeId id, const QString& newTitle);
    void duplicateNodeRequested(ste::NodeId id);
    void moveNodeRequested(ste::NodeId sourceId, std::optional<ste::NodeId> targetParentId,
                           int targetRow);
    void moveToTrashRequested(ste::NodeId id);
    void deletePermanentlyRequested(ste::NodeId id);

protected:
    void changeEvent(QEvent* event) override; // NFR-17: light hibernation on minimize
    void closeEvent(QCloseEvent* event) override;

private slots:
    void showSidebarContextMenu(const QPoint& pos);
    void triggerRenameCurrentNode();

private:
    bool confirmAction(const QString& title, const QString& message, bool isDestructive);

    QSplitter* m_splitter = nullptr;
    NodeTreeModel* m_nodeTreeModel = nullptr;
    QTreeView* m_sidebarTreeView = nullptr;
    QWidget* m_editorPlaceholder = nullptr;
    QShortcut* m_renameShortcut = nullptr;
    ConfirmationCallback m_confirmationCallback;
};

} // namespace ste
