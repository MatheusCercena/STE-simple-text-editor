#pragma once

#include "utils/Types.h"

#include <QColor>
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
class QResizeEvent;
class QShortcut;
class QShowEvent;
class QSplitter;
class QToolButton;
class QTreeView;
class QWidget;

namespace ste {

class DatabaseWorker;
class MainToolbar;
class NodeTreeModel;
class NoteEditor;
class TrashDialog;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    using ConfirmationCallback =
        std::function<bool(const QString& title, const QString& message, bool isDestructive)>;
    using ColorPickerCallback =
        std::function<QColor(const QColor& initialColor, const QString& title)>;

    explicit MainWindow(QWidget* parent = nullptr);

    MainToolbar* mainToolbar() const noexcept;
    QToolButton* toolbarRevealButton() const noexcept;
    QSplitter* sidebarSplitter() const noexcept;
    QWidget* headingIndexContainer() const noexcept;
    NodeTreeModel* nodeTreeModel() const noexcept;
    QTreeView* sidebarTreeView() const noexcept;
    NoteEditor* noteEditor() const noexcept;
    QAction* openTrashAction() const noexcept;
    TrashDialog* trashDialog() const noexcept;
    bool isToolbarPinned() const noexcept;

    void bindDatabaseWorker(DatabaseWorker* worker);
    void setConfirmationCallback(ConfirmationCallback callback);
    void setColorPickerCallback(ColorPickerCallback callback);
    std::unique_ptr<QMenu> createSidebarContextMenu(const QModelIndex& index);

public slots:
    void setToolbarPinned(bool pinned);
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
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private slots:
    void showSidebarContextMenu(const QPoint& pos);
    void triggerRenameCurrentNode();

private:
    bool confirmAction(const QString& title, const QString& message, bool isDestructive);
    QColor pickColor(const QColor& initialColor, const QString& title);
    void wireToolbarToEditor();
    void updateRevealButtonGeometry();
    std::vector<NodeId> collectExpandedNodeIds() const;
    void applyTreeNodesUpdate(std::vector<NodeMeta> activeNodes, std::optional<NodeId> focusNodeId);
    void handleWorkerOperationFailed(const QString& operation, const QString& error);

    MainToolbar* m_mainToolbar = nullptr;
    QToolButton* m_toolbarRevealButton = nullptr;
    QSplitter* m_splitter = nullptr;
    QSplitter* m_sidebarSplitter = nullptr;
    NodeTreeModel* m_nodeTreeModel = nullptr;
    QTreeView* m_sidebarTreeView = nullptr;
    QWidget* m_headingIndexContainer = nullptr;
    NoteEditor* m_noteEditor = nullptr;
    QShortcut* m_renameShortcut = nullptr;
    TrashDialog* m_trashDialog = nullptr;
    QPointer<DatabaseWorker> m_databaseWorker;
    std::vector<QMetaObject::Connection> m_workerConnections;
    ConfirmationCallback m_confirmationCallback;
    ColorPickerCallback m_colorPickerCallback;
    bool m_toolbarPinned = true;
};

} // namespace ste
