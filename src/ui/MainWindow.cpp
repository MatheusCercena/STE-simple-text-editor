#include "ui/MainWindow.h"

#include "models/NodeTreeModel.h"
#include "persistence/DatabaseWorker.h"
#include "ui/MainToolbar.h"
#include "ui/NoteEditor.h"
#include "ui/TrashDialog.h"

#include <QAbstractItemView>
#include <QAction>
#include <QCloseEvent>
#include <QColor>
#include <QColorDialog>
#include <QEvent>
#include <QIcon>
#include <QKeySequence>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QPixmap>
#include <QPoint>
#include <QResizeEvent>
#include <QShortcut>
#include <QShowEvent>
#include <QSize>
#include <QSplitter>
#include <QString>
#include <QToolButton>
#include <QTreeView>
#include <QWidget>

#include <utility>

namespace ste {

namespace {
constexpr int kDefaultWindowWidth = 1024;
constexpr int kDefaultWindowHeight = 640;
constexpr int kDefaultSidebarWidth = 260;
constexpr int kMinimumSidebarWidth = 180;
constexpr int kRevealButtonSize = 24;
constexpr int kRevealButtonMargin = 6;

QIcon makeRevealToolbarIcon() {
    constexpr int kIconSize = 14;
    QPixmap pixmap(kIconSize, kIconSize);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(QColor(Qt::white));
    pen.setWidthF(1.5);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(pen);

    // Subtle downward chevron signaling toolbar reveal.
    painter.drawLine(QPointF(3.0, 5.0), QPointF(7.0, 9.0));
    painter.drawLine(QPointF(7.0, 9.0), QPointF(11.0, 5.0));

    return QIcon(pixmap);
}
} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("Simple Text Editor"));
    resize(kDefaultWindowWidth, kDefaultWindowHeight);
    setAnimated(false);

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
        "QMainWindow,"
        "QSplitter#sidebarSplitter,"
        "QWidget#headingIndexContainer,"
        "QTextEdit#noteEditor { background-color: #000000; color: #FFFFFF; border: none; }"
        "QSplitter::handle:horizontal { background-color: #1F1F1F; width: 2px; }"
        "QSplitter::handle:vertical { background-color: #1F1F1F; height: 2px; }"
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
        "QToolButton#toolbarRevealButton {"
        "  background-color: #0D0D0D;"
        "  color: #FFFFFF;"
        "  border: 1px solid #2A2A2A;"
        "  border-radius: 3px;"
        "}"
        "QToolButton#toolbarRevealButton:hover {"
        "  background-color: #222222;"
        "  border-color: #444444;"
        "}"
        "QMenu {"
        "  background-color: #0D0D0D;"
        "  color: #FFFFFF;"
        "  border: 1px solid #2A2A2A;"
        "}"
        "QMenu::item:selected { background-color: #222222; }"
        "QMenu::item:disabled { color: #666666; }"));

    // Single top toolbar without any traditional menu bar (FR-01, FR-02, FR-05, FR-08).
    m_mainToolbar = new MainToolbar(this);
    addToolBar(Qt::TopToolBarArea, m_mainToolbar);
    connect(m_mainToolbar, &MainToolbar::trashRequested, this, &MainWindow::openTrashDialog);
    connect(m_mainToolbar, &MainToolbar::pinToggled, this, &MainWindow::setToolbarPinned);

    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setObjectName(QStringLiteral("mainSplitter"));
    m_splitter->setChildrenCollapsible(false);

    // Left sidebar: upper node tree + hidden-by-default lower heading container (FR-08).
    m_sidebarSplitter = new QSplitter(Qt::Vertical, m_splitter);
    m_sidebarSplitter->setObjectName(QStringLiteral("sidebarSplitter"));
    m_sidebarSplitter->setChildrenCollapsible(false);
    m_sidebarSplitter->setMinimumWidth(kMinimumSidebarWidth);
    m_sidebarSplitter->setPalette(darkPalette);
    m_sidebarSplitter->setAutoFillBackground(true);

    m_nodeTreeModel = new NodeTreeModel(this);

    m_sidebarTreeView = new QTreeView(m_sidebarSplitter);
    m_sidebarTreeView->setObjectName(QStringLiteral("sidebarTreeView"));
    m_sidebarTreeView->setModel(m_nodeTreeModel);
    m_sidebarTreeView->setHeaderHidden(true);
    m_sidebarTreeView->setSelectionMode(QAbstractItemView::SingleSelection);
    m_sidebarTreeView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_sidebarTreeView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_sidebarTreeView->setUniformRowHeights(true);
    m_sidebarTreeView->setAnimated(false);
    m_sidebarTreeView->setPalette(darkPalette);
    m_sidebarTreeView->setDragEnabled(true);
    m_sidebarTreeView->setAcceptDrops(true);
    m_sidebarTreeView->setDropIndicatorShown(true);
    m_sidebarTreeView->setDragDropMode(QAbstractItemView::InternalMove);
    m_sidebarTreeView->setDefaultDropAction(Qt::MoveAction);
    m_sidebarTreeView->setContextMenuPolicy(Qt::CustomContextMenu);

    m_headingIndexContainer = new QWidget(m_sidebarSplitter);
    m_headingIndexContainer->setObjectName(QStringLiteral("headingIndexContainer"));
    m_headingIndexContainer->setPalette(darkPalette);
    m_headingIndexContainer->setAutoFillBackground(true);
    m_headingIndexContainer->setVisible(false);

    m_sidebarSplitter->addWidget(m_sidebarTreeView);
    m_sidebarSplitter->addWidget(m_headingIndexContainer);
    m_sidebarSplitter->setStretchFactor(0, 1);
    m_sidebarSplitter->setStretchFactor(1, 0);

    m_renameShortcut = new QShortcut(QKeySequence(Qt::Key_F2), m_sidebarTreeView, nullptr, nullptr,
                                     Qt::WidgetShortcut);

    connect(m_sidebarTreeView, &QWidget::customContextMenuRequested, this,
            &MainWindow::showSidebarContextMenu);
    connect(m_renameShortcut, &QShortcut::activated, this, &MainWindow::triggerRenameCurrentNode);
    connect(m_nodeTreeModel, &NodeTreeModel::nodeMoveRequested, this,
            &MainWindow::moveNodeRequested);
    connect(m_nodeTreeModel, &NodeTreeModel::nodeRenameRequested, this,
            &MainWindow::renameNodeRequested);

    m_noteEditor = new NoteEditor(m_splitter);

    m_splitter->addWidget(m_sidebarSplitter);
    m_splitter->addWidget(m_noteEditor);
    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setSizes({kDefaultSidebarWidth, kDefaultWindowWidth - kDefaultSidebarWidth});

    setCentralWidget(m_splitter);

    // Discreet corner button shown only when the toolbar is unpinned/hidden (FR-05).
    m_toolbarRevealButton = new QToolButton(this);
    m_toolbarRevealButton->setObjectName(QStringLiteral("toolbarRevealButton"));
    m_toolbarRevealButton->setIcon(makeRevealToolbarIcon());
    m_toolbarRevealButton->setIconSize(QSize(14, 14));
    m_toolbarRevealButton->setFixedSize(kRevealButtonSize, kRevealButtonSize);
    m_toolbarRevealButton->setToolTip(QStringLiteral("Show toolbar"));
    m_toolbarRevealButton->setAccessibleName(QStringLiteral("Show toolbar"));
    m_toolbarRevealButton->setVisible(false);
    connect(m_toolbarRevealButton, &QToolButton::clicked, this,
            [this]() { setToolbarPinned(true); });
    updateRevealButtonGeometry();

    wireToolbarToEditor();
    m_mainToolbar->syncFormatState(m_noteEditor->currentFormatState());
}

MainToolbar* MainWindow::mainToolbar() const noexcept {
    return m_mainToolbar;
}

QToolButton* MainWindow::toolbarRevealButton() const noexcept {
    return m_toolbarRevealButton;
}

QSplitter* MainWindow::sidebarSplitter() const noexcept {
    return m_sidebarSplitter;
}

QWidget* MainWindow::headingIndexContainer() const noexcept {
    return m_headingIndexContainer;
}

NodeTreeModel* MainWindow::nodeTreeModel() const noexcept {
    return m_nodeTreeModel;
}

QTreeView* MainWindow::sidebarTreeView() const noexcept {
    return m_sidebarTreeView;
}

NoteEditor* MainWindow::noteEditor() const noexcept {
    return m_noteEditor;
}

QAction* MainWindow::openTrashAction() const noexcept {
    return m_mainToolbar != nullptr ? m_mainToolbar->trashAction() : nullptr;
}

TrashDialog* MainWindow::trashDialog() const noexcept {
    return m_trashDialog;
}

bool MainWindow::isToolbarPinned() const noexcept {
    return m_toolbarPinned;
}

void MainWindow::setToolbarPinned(bool pinned) {
    m_toolbarPinned = pinned;
    if (m_mainToolbar != nullptr) {
        m_mainToolbar->setPinned(pinned);
        m_mainToolbar->setVisible(pinned);
    }
    if (m_toolbarRevealButton != nullptr) {
        m_toolbarRevealButton->setVisible(!pinned);
        if (!pinned) {
            updateRevealButtonGeometry();
            m_toolbarRevealButton->raise();
        }
    }
}

void MainWindow::bindDatabaseWorker(DatabaseWorker* worker) {
    if (m_databaseWorker == worker) {
        return;
    }

    for (const QMetaObject::Connection& conn : m_workerConnections) {
        QObject::disconnect(conn);
    }
    m_workerConnections.clear();

    m_databaseWorker = worker;
    if (worker == nullptr) {
        return;
    }

    m_workerConnections.push_back(
        connect(this, &MainWindow::addSiblingRequested, this, [this](NodeId referenceNodeId) {
            if (!m_databaseWorker) {
                return;
            }
            const QModelIndex refIdx = m_nodeTreeModel->indexForNodeId(referenceNodeId);
            std::optional<NodeId> parentId;
            int sortOrder = 0;
            if (refIdx.isValid()) {
                const QModelIndex parentIdx = m_nodeTreeModel->parent(refIdx);
                if (parentIdx.isValid()) {
                    parentId = m_nodeTreeModel->nodeIdForIndex(parentIdx);
                }
                sortOrder = refIdx.row() + 1;
            } else {
                sortOrder = m_nodeTreeModel->rowCount();
            }

            DatabaseWorker* target = m_databaseWorker.data();
            const QString title = QStringLiteral("New Note");
            QMetaObject::invokeMethod(
                target,
                [target, parentId, sortOrder, title]() {
                    target->createNode(parentId, sortOrder, title);
                },
                Qt::QueuedConnection);
        }));

    m_workerConnections.push_back(
        connect(this, &MainWindow::addChildRequested, this, [this](NodeId parentNodeId) {
            if (!m_databaseWorker) {
                return;
            }
            const QModelIndex parentIdx = m_nodeTreeModel->indexForNodeId(parentNodeId);
            const int sortOrder = parentIdx.isValid() ? m_nodeTreeModel->rowCount(parentIdx) : 0;

            DatabaseWorker* target = m_databaseWorker.data();
            const QString title = QStringLiteral("New Note");
            QMetaObject::invokeMethod(
                target,
                [target, parentNodeId, sortOrder, title]() {
                    target->createNode(parentNodeId, sortOrder, title);
                },
                Qt::QueuedConnection);
        }));

    m_workerConnections.push_back(connect(this, &MainWindow::renameNodeRequested, worker,
                                          &DatabaseWorker::renameNode, Qt::QueuedConnection));
    m_workerConnections.push_back(connect(this, &MainWindow::duplicateNodeRequested, worker,
                                          &DatabaseWorker::duplicateNode, Qt::QueuedConnection));
    m_workerConnections.push_back(connect(this, &MainWindow::moveNodeRequested, worker,
                                          &DatabaseWorker::moveNode, Qt::QueuedConnection));
    m_workerConnections.push_back(connect(this, &MainWindow::moveToTrashRequested, worker,
                                          &DatabaseWorker::moveToTrash, Qt::QueuedConnection));
    m_workerConnections.push_back(connect(this, &MainWindow::deletePermanentlyRequested, worker,
                                          &DatabaseWorker::deletePermanently,
                                          Qt::QueuedConnection));

    m_workerConnections.push_back(connect(worker, &DatabaseWorker::treeNodesUpdated, this,
                                          &MainWindow::applyTreeNodesUpdate, Qt::QueuedConnection));
    m_workerConnections.push_back(connect(
        worker, &DatabaseWorker::trashNodesLoaded, this,
        [this](std::vector<NodeMeta> trashNodes) {
            if (m_trashDialog != nullptr) {
                m_trashDialog->setTrashNodes(trashNodes);
            }
        },
        Qt::QueuedConnection));
    m_workerConnections.push_back(connect(worker, &DatabaseWorker::operationFailed, this,
                                          &MainWindow::handleWorkerOperationFailed,
                                          Qt::QueuedConnection));
}

void MainWindow::setConfirmationCallback(ConfirmationCallback callback) {
    m_confirmationCallback = std::move(callback);
}

void MainWindow::setColorPickerCallback(ColorPickerCallback callback) {
    m_colorPickerCallback = std::move(callback);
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

void MainWindow::openTrashDialog() {
    if (m_trashDialog == nullptr) {
        m_trashDialog = new TrashDialog(this);
        connect(m_trashDialog, &TrashDialog::restoreRequested, this, [this](NodeId id) {
            if (!m_databaseWorker) {
                return;
            }
            DatabaseWorker* target = m_databaseWorker.data();
            QMetaObject::invokeMethod(
                target, [target, id]() { target->restoreFromTrash(id); }, Qt::QueuedConnection);
        });
        connect(m_trashDialog, &TrashDialog::deletePermanentlyRequested, this, [this](NodeId id) {
            if (!m_databaseWorker) {
                return;
            }
            DatabaseWorker* target = m_databaseWorker.data();
            QMetaObject::invokeMethod(
                target, [target, id]() { target->deletePermanently(id); }, Qt::QueuedConnection);
        });
        connect(m_trashDialog, &TrashDialog::emptyTrashRequested, this, [this]() {
            if (!m_databaseWorker) {
                return;
            }
            DatabaseWorker* target = m_databaseWorker.data();
            QMetaObject::invokeMethod(target, &DatabaseWorker::emptyTrash, Qt::QueuedConnection);
        });
    }

    m_trashDialog->show();
    m_trashDialog->raise();
    m_trashDialog->activateWindow();

    if (m_databaseWorker) {
        QMetaObject::invokeMethod(m_databaseWorker.data(), &DatabaseWorker::fetchTrashNodes,
                                  Qt::QueuedConnection);
    }
}

void MainWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
}

void MainWindow::closeEvent(QCloseEvent* event) {
    QMainWindow::closeEvent(event);
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    updateRevealButtonGeometry();
}

void MainWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    updateRevealButtonGeometry();
}

void MainWindow::updateRevealButtonGeometry() {
    if (m_toolbarRevealButton == nullptr) {
        return;
    }
    const int x = width() - m_toolbarRevealButton->width() - kRevealButtonMargin;
    const int y = kRevealButtonMargin;
    m_toolbarRevealButton->move(x > 0 ? x : 0, y);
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

QColor MainWindow::pickColor(const QColor& initialColor, const QString& title) {
    if (m_colorPickerCallback) {
        return m_colorPickerCallback(initialColor, title);
    }
    return QColorDialog::getColor(initialColor.isValid() ? initialColor : QColor(Qt::white), this,
                                  title, QColorDialog::ShowAlphaChannel);
}

void MainWindow::wireToolbarToEditor() {
    // Section 1: Basic actions.
    connect(m_mainToolbar, &MainToolbar::cutRequested, m_noteEditor, &QTextEdit::cut);
    connect(m_mainToolbar, &MainToolbar::copyRequested, m_noteEditor, &QTextEdit::copy);
    connect(m_mainToolbar, &MainToolbar::pasteRequested, m_noteEditor, &QTextEdit::paste);
    connect(m_mainToolbar, &MainToolbar::undoRequested, m_noteEditor, &QTextEdit::undo);
    connect(m_mainToolbar, &MainToolbar::redoRequested, m_noteEditor, &QTextEdit::redo);

    // Section 2: Typography.
    connect(m_mainToolbar, &MainToolbar::fontCategorySelected, m_noteEditor,
            &NoteEditor::applyFontCategory);
    connect(m_mainToolbar, &MainToolbar::fontPointSizeSelected, m_noteEditor,
            &NoteEditor::applyFontPointSize);
    connect(m_mainToolbar, &MainToolbar::headingLevelSelected, m_noteEditor,
            &NoteEditor::applyHeadingLevel);

    // Section 3: Character style.
    connect(m_mainToolbar, &MainToolbar::boldToggled, m_noteEditor, &NoteEditor::toggleBold);
    connect(m_mainToolbar, &MainToolbar::italicToggled, m_noteEditor, &NoteEditor::toggleItalic);
    connect(m_mainToolbar, &MainToolbar::underlineToggled, m_noteEditor,
            &NoteEditor::toggleUnderline);
    connect(m_mainToolbar, &MainToolbar::textColorPickerRequested, this, [this]() {
        const QColor chosen =
            pickColor(m_noteEditor->currentFormatState().textColor, QStringLiteral("Text Color"));
        if (chosen.isValid()) {
            m_noteEditor->setTextColorValue(chosen);
        }
    });
    connect(m_mainToolbar, &MainToolbar::highlightColorPickerRequested, this, [this]() {
        const QColor chosen = pickColor(m_noteEditor->currentFormatState().highlightColor,
                                        QStringLiteral("Highlight Color"));
        if (chosen.isValid()) {
            m_noteEditor->setHighlightColorValue(chosen);
        }
    });
    connect(m_mainToolbar, &MainToolbar::toggleCaseRequested, m_noteEditor,
            &NoteEditor::toggleSelectionCase);

    // Section 4: Paragraph.
    connect(m_mainToolbar, &MainToolbar::alignmentSelected, m_noteEditor,
            &NoteEditor::setParagraphAlignment);
    connect(m_mainToolbar, &MainToolbar::decreaseIndentRequested, m_noteEditor,
            &NoteEditor::decreaseIndent);
    connect(m_mainToolbar, &MainToolbar::increaseIndentRequested, m_noteEditor,
            &NoteEditor::increaseIndent);

    // Section 5: Lists.
    connect(m_mainToolbar, &MainToolbar::listStyleSelected, m_noteEditor,
            &NoteEditor::setListStyle);
    connect(m_mainToolbar, &MainToolbar::listToggleRequested, m_noteEditor,
            &NoteEditor::toggleListStyle);

    // Section 6: Text zoom.
    connect(m_mainToolbar, &MainToolbar::zoomOutRequested, m_noteEditor, &NoteEditor::zoomOutStep);
    connect(m_mainToolbar, &MainToolbar::zoomResetRequested, m_noteEditor, &NoteEditor::resetZoom);
    connect(m_mainToolbar, &MainToolbar::zoomInRequested, m_noteEditor, &NoteEditor::zoomInStep);

    // Editor -> Toolbar sync.
    connect(m_noteEditor, &NoteEditor::zoomPercentChanged, m_mainToolbar,
            &MainToolbar::setZoomPercent);
    connect(m_noteEditor, &NoteEditor::formatStateChanged, m_mainToolbar,
            &MainToolbar::syncFormatState);
}

std::vector<NodeId> MainWindow::collectExpandedNodeIds() const {
    std::vector<NodeId> expanded;
    std::vector<QModelIndex> stack;
    stack.emplace_back();

    while (!stack.empty()) {
        const QModelIndex parentIdx = stack.back();
        stack.pop_back();
        const int rows = m_nodeTreeModel->rowCount(parentIdx);
        for (int row = 0; row < rows; ++row) {
            const QModelIndex childIdx = m_nodeTreeModel->index(row, 0, parentIdx);
            if (!childIdx.isValid()) {
                continue;
            }
            if (m_sidebarTreeView->isExpanded(childIdx)) {
                const NodeId id = m_nodeTreeModel->nodeIdForIndex(childIdx);
                if (id != 0) {
                    expanded.push_back(id);
                }
            }
            if (m_nodeTreeModel->rowCount(childIdx) > 0) {
                stack.push_back(childIdx);
            }
        }
    }

    return expanded;
}

void MainWindow::applyTreeNodesUpdate(std::vector<NodeMeta> activeNodes,
                                      std::optional<NodeId> focusNodeId) {
    const std::vector<NodeId> expandedNodeIds = collectExpandedNodeIds();

    m_nodeTreeModel->resetFromMetadata(std::move(activeNodes));

    for (const NodeId id : expandedNodeIds) {
        const QModelIndex idx = m_nodeTreeModel->indexForNodeId(id);
        if (idx.isValid()) {
            m_sidebarTreeView->expand(idx);
        }
    }

    if (!focusNodeId.has_value()) {
        return;
    }

    const QModelIndex targetIdx = m_nodeTreeModel->indexForNodeId(*focusNodeId);
    if (!targetIdx.isValid()) {
        return;
    }

    QModelIndex ancestor = m_nodeTreeModel->parent(targetIdx);
    while (ancestor.isValid()) {
        m_sidebarTreeView->expand(ancestor);
        ancestor = m_nodeTreeModel->parent(ancestor);
    }

    m_sidebarTreeView->setCurrentIndex(targetIdx);
    m_sidebarTreeView->scrollTo(targetIdx);
}

void MainWindow::handleWorkerOperationFailed(const QString& operation, const QString& error) {
    if (m_trashDialog != nullptr && m_trashDialog->isVisible()) {
        m_trashDialog->setErrorMessage(QStringLiteral("%1: %2").arg(operation, error));
    }
    emit databaseErrorOccurred(operation, error);
}

} // namespace ste
