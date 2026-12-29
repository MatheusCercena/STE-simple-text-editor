#include "ui/MainWindow.h"

#include "models/NodeTreeModel.h"

#include <QAbstractItemView>
#include <QAction>
#include <QCloseEvent>
#include <QColor>
#include <QEvent>
#include <QKeySequence>
#include <QMenu>
#include <QMessageBox>
#include <QPalette>
#include <QPoint>
#include <QShortcut>
#include <QSplitter>
#include <QString>
#include <QTreeView>
#include <QWidget>

#include <utility>

namespace ste {

namespace {
constexpr int kDefaultWindowWidth = 1024;
constexpr int kDefaultWindowHeight = 640;
constexpr int kDefaultSidebarWidth = 260;
constexpr int kMinimumSidebarWidth = 180;
} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("Simple Text Editor"));
    resize(kDefaultWindowWidth, kDefaultWindowHeight);

    // Fixed pure-black theme (#000000) with high-contrast foreground text (FR-04).
    QPalette darkPalette = palette();
    darkPalette.setColor(QPalette::Window, QColor(Qt::black));
    darkPalette.setColor(QPalette::Base, QColor(Qt::black));
    darkPalette.setColor(QPalette::AlternateBase, QColor(0x0D, 0x0D, 0x0D));
    darkPalette.setColor(QPalette::WindowText, QColor(Qt::white));
    darkPalette.setColor(QPalette::Text, QColor(Qt::white));
    darkPalette.setColor(QPalette::Highlight, QColor(0x22, 0x22, 0x22));
    darkPalette.setColor(QPalette::HighlightedText, QColor(Qt::white));
    setPalette(darkPalette);
    setAutoFillBackground(true);

    setStyleSheet(QStringLiteral(
        "QMainWindow, QWidget#editorPlaceholder { background-color: #000000; color: #FFFFFF; }"
        "QSplitter::handle { background-color: #1F1F1F; width: 2px; }"
        "QTreeView#sidebarTreeView {"
        "  background-color: #000000;"
        "  color: #FFFFFF;"
        "  border: none;"
        "  outline: 0;"
        "}"
        "QTreeView#sidebarTreeView::item { padding: 3px 6px; }"
        "QTreeView#sidebarTreeView::item:selected {"
        "  background-color: #222222;"
        "  color: #FFFFFF;"
        "}"
        "QTreeView#sidebarTreeView::item:hover {"
        "  background-color: #141414;"
        "}"
        "QMenu {"
        "  background-color: #0D0D0D;"
        "  color: #FFFFFF;"
        "  border: 1px solid #2A2A2A;"
        "}"
        "QMenu::item:selected { background-color: #222222; }"
        "QMenu::item:disabled { color: #666666; }"));

    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setObjectName(QStringLiteral("mainSplitter"));
    m_splitter->setChildrenCollapsible(false);

    m_nodeTreeModel = new NodeTreeModel(this);

    m_sidebarTreeView = new QTreeView(m_splitter);
    m_sidebarTreeView->setObjectName(QStringLiteral("sidebarTreeView"));
    m_sidebarTreeView->setModel(m_nodeTreeModel);
    m_sidebarTreeView->setHeaderHidden(true);
    m_sidebarTreeView->setSelectionMode(QAbstractItemView::SingleSelection);
    m_sidebarTreeView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_sidebarTreeView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_sidebarTreeView->setUniformRowHeights(true);
    m_sidebarTreeView->setMinimumWidth(kMinimumSidebarWidth);
    m_sidebarTreeView->setPalette(darkPalette);
    m_sidebarTreeView->setDragEnabled(true);
    m_sidebarTreeView->setAcceptDrops(true);
    m_sidebarTreeView->setDropIndicatorShown(true);
    m_sidebarTreeView->setDragDropMode(QAbstractItemView::InternalMove);
    m_sidebarTreeView->setDefaultDropAction(Qt::MoveAction);
    m_sidebarTreeView->setContextMenuPolicy(Qt::CustomContextMenu);

    m_renameShortcut = new QShortcut(QKeySequence(Qt::Key_F2), m_sidebarTreeView, nullptr, nullptr,
                                     Qt::WidgetShortcut);

    connect(m_sidebarTreeView, &QWidget::customContextMenuRequested, this,
            &MainWindow::showSidebarContextMenu);
    connect(m_renameShortcut, &QShortcut::activated, this, &MainWindow::triggerRenameCurrentNode);
    connect(m_nodeTreeModel, &NodeTreeModel::nodeMoveRequested, this,
            &MainWindow::moveNodeRequested);
    connect(m_nodeTreeModel, &NodeTreeModel::nodeRenameRequested, this,
            &MainWindow::renameNodeRequested);

    m_editorPlaceholder = new QWidget(m_splitter);
    m_editorPlaceholder->setObjectName(QStringLiteral("editorPlaceholder"));
    m_editorPlaceholder->setPalette(darkPalette);
    m_editorPlaceholder->setAutoFillBackground(true);

    m_splitter->addWidget(m_sidebarTreeView);
    m_splitter->addWidget(m_editorPlaceholder);
    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setSizes({kDefaultSidebarWidth, kDefaultWindowWidth - kDefaultSidebarWidth});

    setCentralWidget(m_splitter);
}

NodeTreeModel* MainWindow::nodeTreeModel() const noexcept {
    return m_nodeTreeModel;
}

QTreeView* MainWindow::sidebarTreeView() const noexcept {
    return m_sidebarTreeView;
}

void MainWindow::setConfirmationCallback(ConfirmationCallback callback) {
    m_confirmationCallback = std::move(callback);
}

std::unique_ptr<QMenu> MainWindow::createSidebarContextMenu(const QModelIndex& index) {
    if (!index.isValid() || index.model() != m_nodeTreeModel) {
        return nullptr;
    }

    const NodeId nodeId = m_nodeTreeModel->nodeIdForIndex(index);
    if (nodeId == 0) {
        return nullptr;
    }

    const QString nodeTitle = m_nodeTreeModel->titleForNodeId(nodeId);
    auto menu = std::make_unique<QMenu>(this);
    menu->setObjectName(QStringLiteral("sidebarContextMenu"));

    QAction* addSiblingAction = menu->addAction(QStringLiteral("Add node (sibling)"));
    addSiblingAction->setObjectName(QStringLiteral("addSiblingAction"));
    connect(addSiblingAction, &QAction::triggered, this,
            [this, nodeId]() { emit addSiblingRequested(nodeId); });

    QAction* addChildAction = menu->addAction(QStringLiteral("Add child (subnode)"));
    addChildAction->setObjectName(QStringLiteral("addChildAction"));
    connect(addChildAction, &QAction::triggered, this,
            [this, nodeId]() { emit addChildRequested(nodeId); });

    QAction* renameAction = menu->addAction(QStringLiteral("Rename node"));
    renameAction->setObjectName(QStringLiteral("renameNodeAction"));
    renameAction->setShortcut(QKeySequence(Qt::Key_F2));
    connect(renameAction, &QAction::triggered, this, [this, nodeId]() {
        const QModelIndex currentIdx = m_nodeTreeModel->indexForNodeId(nodeId);
        if (currentIdx.isValid()) {
            m_sidebarTreeView->setCurrentIndex(currentIdx);
            m_sidebarTreeView->edit(currentIdx);
        }
    });

    QAction* duplicateAction = menu->addAction(QStringLiteral("Duplicate node and subtrees"));
    duplicateAction->setObjectName(QStringLiteral("duplicateNodeAction"));
    connect(duplicateAction, &QAction::triggered, this,
            [this, nodeId]() { emit duplicateNodeRequested(nodeId); });

    menu->addSeparator();

    QAction* moveUpAction = menu->addAction(QStringLiteral("Move 1 level up"));
    moveUpAction->setObjectName(QStringLiteral("moveLevelUpAction"));
    moveUpAction->setEnabled(m_nodeTreeModel->canMoveLevelUp(nodeId));
    connect(moveUpAction, &QAction::triggered, this, [this, nodeId]() {
        const auto target = m_nodeTreeModel->moveLevelUpTarget(nodeId);
        if (target.has_value()) {
            emit moveNodeRequested(nodeId, target->parentId, target->row);
        }
    });

    QAction* moveDownAction = menu->addAction(QStringLiteral("Move 1 level down"));
    moveDownAction->setObjectName(QStringLiteral("moveLevelDownAction"));
    moveDownAction->setEnabled(m_nodeTreeModel->canMoveLevelDown(nodeId));
    connect(moveDownAction, &QAction::triggered, this, [this, nodeId]() {
        const auto target = m_nodeTreeModel->moveLevelDownTarget(nodeId);
        if (target.has_value()) {
            emit moveNodeRequested(nodeId, target->parentId, target->row);
        }
    });

    menu->addSeparator();

    QAction* trashAction = menu->addAction(QStringLiteral("Delete (move to trash)"));
    trashAction->setObjectName(QStringLiteral("moveToTrashAction"));
    connect(trashAction, &QAction::triggered, this, [this, nodeId, nodeTitle]() {
        const bool confirmed =
            confirmAction(QStringLiteral("Move to Trash"),
                          QStringLiteral("Move \"%1\" to the trash?").arg(nodeTitle), false);
        if (confirmed) {
            emit moveToTrashRequested(nodeId);
        }
    });

    QAction* permanentDeleteAction = menu->addAction(QStringLiteral("Delete permanently"));
    permanentDeleteAction->setObjectName(QStringLiteral("deletePermanentlyAction"));
    connect(permanentDeleteAction, &QAction::triggered, this, [this, nodeId, nodeTitle]() {
        const bool firstConfirmed = confirmAction(
            QStringLiteral("Delete Permanently"),
            QStringLiteral("Permanently delete \"%1\" and all its subnodes?").arg(nodeTitle), true);
        if (!firstConfirmed) {
            return;
        }
        const bool secondConfirmed =
            confirmAction(QStringLiteral("Confirm Permanent Deletion"),
                          QStringLiteral("This action is irreversible. Permanently delete \"%1\"?")
                              .arg(nodeTitle),
                          true);
        if (secondConfirmed) {
            emit deletePermanentlyRequested(nodeId);
        }
    });

    return menu;
}

void MainWindow::expandAllNodes() {
    m_sidebarTreeView->expandAll();
}

void MainWindow::collapseAllNodes() {
    m_sidebarTreeView->collapseAll();
}

void MainWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
}

void MainWindow::closeEvent(QCloseEvent* event) {
    QMainWindow::closeEvent(event);
}

void MainWindow::showSidebarContextMenu(const QPoint& pos) {
    const QModelIndex index = m_sidebarTreeView->indexAt(pos);
    if (!index.isValid()) {
        return;
    }

    m_sidebarTreeView->setCurrentIndex(index);
    auto menu = createSidebarContextMenu(index);
    if (menu) {
        menu->exec(m_sidebarTreeView->viewport()->mapToGlobal(pos));
    }
}

void MainWindow::triggerRenameCurrentNode() {
    const QModelIndex current = m_sidebarTreeView->currentIndex();
    if (current.isValid()) {
        m_sidebarTreeView->edit(current);
    }
}

bool MainWindow::confirmAction(const QString& title, const QString& message, bool isDestructive) {
    if (m_confirmationCallback) {
        return m_confirmationCallback(title, message, isDestructive);
    }

    const QMessageBox::StandardButton choice =
        isDestructive ? QMessageBox::warning(this, title, message,
                                             QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                      : QMessageBox::question(this, title, message,
                                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    return choice == QMessageBox::Yes;
}

} // namespace ste
