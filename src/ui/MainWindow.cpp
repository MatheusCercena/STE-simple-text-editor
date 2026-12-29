#include "ui/MainWindow.h"

#include "app/SessionController.h"
#include "models/NodeTreeModel.h"
#include "persistence/DatabaseWorker.h"
#include "ui/MainToolbar.h"
#include "ui/NoteDocument.h"
#include "ui/NoteEditor.h"
#include "ui/SidebarWidget.h"
#include "ui/TrashDialog.h"

#include <QAction>
#include <QCloseEvent>
#include <QColor>
#include <QColorDialog>
#include <QEvent>
#include <QEventLoop>
#include <QIcon>
#include <QItemSelectionModel>
#include <QMenu>
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QPixmap>
#include <QResizeEvent>
#include <QScopedValueRollback>
#include <QShowEvent>
#include <QSize>
#include <QSplitter>
#include <QString>
#include <QTextDocument>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QWidget>
#include <QWindowStateChangeEvent>

#include <utility>

namespace ste {

namespace {
constexpr int kDefaultWindowWidth = 1024;
constexpr int kDefaultWindowHeight = 640;
constexpr int kDefaultSidebarWidth = 260;
constexpr int kRevealButtonSize = 24;
constexpr int kRevealButtonMargin = 6;
constexpr int kCloseFlushTimeoutMs = 2000;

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
        "QLabel#headingIndexHeader {"
        "  background-color: #000000;"
        "  color: #888888;"
        "  padding: 4px 8px;"
        "  border-bottom: 1px solid #1F1F1F;"
        "  font-weight: bold;"
        "}"
        "QLabel#headingIndexEmptyLabel {"
        "  background-color: #000000;"
        "  color: #666666;"
        "  padding: 6px 8px;"
        "}"
        "QListWidget#headingIndexList {"
        "  background-color: #000000;"
        "  color: #FFFFFF;"
        "  border: none;"
        "  outline: 0;"
        "}"
        "QListWidget#headingIndexList::item:selected {"
        "  background-color: #222222;"
        "  color: #FFFFFF;"
        "}"
        "QListWidget#headingIndexList::item:hover {"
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
    connect(m_mainToolbar, &MainToolbar::saveFileRequested, this, [this]() {
        if (m_sessionController != nullptr) {
            m_sessionController->flushNow();
        }
    });
    connect(m_mainToolbar, &MainToolbar::trashRequested, this, &MainWindow::openTrashDialog);
    connect(m_mainToolbar, &MainToolbar::pinToggled, this, &MainWindow::setToolbarPinned);

    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setObjectName(QStringLiteral("mainSplitter"));
    m_splitter->setChildrenCollapsible(false);

    // Left sidebar: upper node tree + hidden-by-default lower heading container (FR-08).
    m_sidebarWidget = new SidebarWidget(m_splitter);
    connect(m_sidebarWidget, &SidebarWidget::addSiblingRequested, this,
            &MainWindow::addSiblingRequested);
    connect(m_sidebarWidget, &SidebarWidget::addChildRequested, this,
            &MainWindow::addChildRequested);
    connect(m_sidebarWidget, &SidebarWidget::renameNodeRequested, this,
            &MainWindow::renameNodeRequested);
    connect(m_sidebarWidget, &SidebarWidget::duplicateNodeRequested, this,
            &MainWindow::duplicateNodeRequested);
    connect(m_sidebarWidget, &SidebarWidget::moveNodeRequested, this,
            &MainWindow::moveNodeRequested);
    connect(m_sidebarWidget, &SidebarWidget::moveToTrashRequested, this, [this](NodeId id) {
        handleNodeInvalidated(id);
        emit moveToTrashRequested(id);
    });
    connect(m_sidebarWidget, &SidebarWidget::deletePermanentlyRequested, this, [this](NodeId id) {
        handleNodeInvalidated(id);
        emit deletePermanentlyRequested(id);
    });
    connect(m_sidebarWidget, &SidebarWidget::headingActivated, this, [this](int blockNumber) {
        if (m_noteEditor != nullptr) {
            m_noteEditor->jumpToBlock(blockNumber);
            m_noteEditor->setFocus();
        }
    });

    m_noteEditor = new NoteEditor(m_splitter);
    m_sessionController = new SessionController(nullptr, this);

    m_splitter->addWidget(m_sidebarWidget);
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
    wireSessionController();
    m_mainToolbar->syncFormatState(m_noteEditor->currentFormatState());
}

MainWindow::~MainWindow() {
    clearCachedDocuments();
}

MainToolbar* MainWindow::mainToolbar() const noexcept {
    return m_mainToolbar;
}

QToolButton* MainWindow::toolbarRevealButton() const noexcept {
    return m_toolbarRevealButton;
}

QSplitter* MainWindow::sidebarSplitter() const noexcept {
    return m_sidebarWidget;
}

QWidget* MainWindow::headingIndexContainer() const noexcept {
    return m_sidebarWidget != nullptr ? m_sidebarWidget->headingIndexContainer() : nullptr;
}

NodeTreeModel* MainWindow::nodeTreeModel() const noexcept {
    return m_sidebarWidget != nullptr ? m_sidebarWidget->nodeTreeModel() : nullptr;
}

QTreeView* MainWindow::sidebarTreeView() const noexcept {
    return m_sidebarWidget != nullptr ? m_sidebarWidget->treeView() : nullptr;
}

NoteEditor* MainWindow::noteEditor() const noexcept {
    return m_noteEditor;
}

SessionController* MainWindow::sessionController() const noexcept {
    return m_sessionController;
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

    const bool hadWorker = (m_databaseWorker != nullptr);
    for (const QMetaObject::Connection& conn : m_workerConnections) {
        QObject::disconnect(conn);
    }
    m_workerConnections.clear();

    if (m_sessionController != nullptr) {
        m_sessionController->clearSession();
    }
    clearCachedDocuments();
    if (hadWorker) {
        clearEditorContent();
    }

    m_databaseWorker = worker;
    if (worker == nullptr) {
        return;
    }

    m_workerConnections.push_back(
        connect(this, &MainWindow::addSiblingRequested, this, [this](NodeId referenceNodeId) {
            if (!m_databaseWorker) {
                return;
            }
            NodeTreeModel* model = nodeTreeModel();
            const QModelIndex refIdx = model->indexForNodeId(referenceNodeId);
            std::optional<NodeId> parentId;
            int sortOrder = 0;
            if (refIdx.isValid()) {
                const QModelIndex parentIdx = model->parent(refIdx);
                if (parentIdx.isValid()) {
                    parentId = model->nodeIdForIndex(parentIdx);
                }
                sortOrder = refIdx.row() + 1;
            } else {
                sortOrder = model->rowCount();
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
            NodeTreeModel* model = nodeTreeModel();
            const QModelIndex parentIdx = model->indexForNodeId(parentNodeId);
            const int sortOrder = parentIdx.isValid() ? model->rowCount(parentIdx) : 0;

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

    m_workerConnections.push_back(connect(worker, &DatabaseWorker::treeNodesUpdated,
                                          m_sidebarWidget, &SidebarWidget::applyTreeNodesUpdate,
                                          Qt::QueuedConnection));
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

    if (m_sessionController != nullptr) {
        m_workerConnections.push_back(
            connect(m_sessionController, &SessionController::requestFetchNodeContent, worker,
                    &DatabaseWorker::fetchNodeContent, Qt::QueuedConnection));
        m_workerConnections.push_back(
            connect(m_sessionController, &SessionController::requestSaveNodeContent, worker,
                    &DatabaseWorker::saveNodeContent, Qt::QueuedConnection));
        m_workerConnections.push_back(
            connect(m_sessionController, &SessionController::requestStoreImage, worker,
                    &DatabaseWorker::storeImageAsync, Qt::QueuedConnection));
        m_workerConnections.push_back(
            connect(m_sessionController, &SessionController::requestReleaseMemory, worker,
                    &DatabaseWorker::releaseMemory, Qt::QueuedConnection));
        m_workerConnections.push_back(
            connect(worker, &DatabaseWorker::nodeContentLoaded, m_sessionController,
                    &SessionController::onNodeContentLoaded, Qt::QueuedConnection));
        m_workerConnections.push_back(connect(worker, &DatabaseWorker::nodeSaved,
                                              m_sessionController, &SessionController::onNodeSaved,
                                              Qt::QueuedConnection));
        m_workerConnections.push_back(
            connect(worker, &DatabaseWorker::imageStored, m_sessionController,
                    &SessionController::onImageStored, Qt::QueuedConnection));
        m_sessionController->startSession();
    }
}

void MainWindow::setConfirmationCallback(ConfirmationCallback callback) {
    if (m_sidebarWidget != nullptr) {
        m_sidebarWidget->setConfirmationCallback(std::move(callback));
    }
}

void MainWindow::setColorPickerCallback(ColorPickerCallback callback) {
    m_colorPickerCallback = std::move(callback);
}

std::unique_ptr<QMenu> MainWindow::createSidebarContextMenu(const QModelIndex& index) {
    return m_sidebarWidget != nullptr ? m_sidebarWidget->createContextMenu(index) : nullptr;
}

void MainWindow::expandAllNodes() {
    if (m_sidebarWidget != nullptr) {
        m_sidebarWidget->expandAllNodes();
    }
}

void MainWindow::collapseAllNodes() {
    if (m_sidebarWidget != nullptr) {
        m_sidebarWidget->collapseAllNodes();
    }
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
            handleNodeInvalidated(id);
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
    if (event == nullptr || event->type() != QEvent::WindowStateChange ||
        m_sessionController == nullptr) {
        return;
    }

    const auto* stateEvent = static_cast<QWindowStateChangeEvent*>(event);
    if (windowState().testFlag(Qt::WindowMinimized)) {
        m_sessionController->handleMinimized();
    } else if (stateEvent->oldState().testFlag(Qt::WindowMinimized) ||
               m_sessionController->isMinimized()) {
        m_sessionController->handleRestored();
    }
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (m_sessionController != nullptr) {
        m_sessionController->flushNow();
        if (m_sessionController->isSaveInFlight() && m_databaseWorker != nullptr) {
            QEventLoop loop;
            QTimer timeoutTimer;
            timeoutTimer.setSingleShot(true);
            const QMetaObject::Connection savedConn =
                connect(m_sessionController, &SessionController::nodeSaveCompleted, &loop,
                        &QEventLoop::quit);
            const QMetaObject::Connection timerConn =
                connect(&timeoutTimer, &QTimer::timeout, &loop, &QEventLoop::quit);
            timeoutTimer.start(kCloseFlushTimeoutMs);
            if (m_sessionController->isSaveInFlight()) {
                loop.exec(QEventLoop::ExcludeUserInputEvents);
            }
            QObject::disconnect(savedConn);
            QObject::disconnect(timerConn);
        }
    }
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

    // Special character insertion (FR-16).
    connect(m_mainToolbar, &MainToolbar::specialCharacterSelected, this, [this](const QString& ch) {
        if (m_noteEditor == nullptr || ch.isEmpty()) {
            return;
        }
        m_noteEditor->setFocus();
        m_noteEditor->insertPlainText(ch);
    });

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

void MainWindow::wireSessionController() {
    if (m_sessionController == nullptr) {
        return;
    }

    m_sessionController->setSnapshotProvider([this]() -> DocumentSnapshot {
        DocumentSnapshot snapshot;
        if (m_noteEditor != nullptr && m_noteEditor->document() != nullptr) {
            snapshot.html = m_noteEditor->toLogicalHtml();
            snapshot.plainText = m_noteEditor->toPlainText();
            snapshot.imageIds = NoteDocument::extractImageIds(snapshot.html);
        }
        return snapshot;
    });

    connect(m_sessionController, &SessionController::statusChanged, m_mainToolbar,
            &MainToolbar::setSaveStatus);
    connect(m_sessionController, &SessionController::noteContentReady, this,
            &MainWindow::applyNoteContent);
    connect(m_sessionController, &SessionController::noteLoadFailed, this,
            [this](NodeId, const QString& error) {
                emit databaseErrorOccurred(QStringLiteral("loadNodeContent"), error);
            });
    connect(m_sessionController, &SessionController::saveFailed, this,
            [this](NodeId, const QString& error) {
                emit databaseErrorOccurred(QStringLiteral("saveNodeContent"), error);
            });
    connect(m_sessionController, &SessionController::imageReady, this,
            [this](NodeId nodeId, int tempToken, ImageId finalId, int width, int height) {
                if (m_noteEditor == nullptr) {
                    return;
                }
                if (m_sessionController != nullptr &&
                    m_sessionController->activeNodeId() == nodeId) {
                    m_noteEditor->resolvePendingImage(tempToken, finalId, width, height);
                    return;
                }
                auto it = m_nodeDocuments.find(nodeId);
                if (it != m_nodeDocuments.end() && it->second.document != nullptr) {
                    NoteEditor::resolvePendingImageInDocument(it->second.document.get(), tempToken,
                                                              finalId, width, height);
                }
            });
    connect(m_sessionController, &SessionController::imageInsertFailed, this,
            [this](NodeId, int, const QString& error) {
                emit databaseErrorOccurred(QStringLiteral("insertImage"), error);
            });
    connect(m_sessionController, &SessionController::nodeSaveCompleted, this,
            [this](NodeId id, bool ok, const QString&) {
                if (ok && m_sessionController != nullptr && !m_sessionController->isDirty() &&
                    m_sessionController->activeNodeId() == id && m_noteEditor != nullptr &&
                    m_noteEditor->document() != nullptr) {
                    m_noteEditor->document()->setModified(false);
                }
            });

    if (m_noteEditor != nullptr) {
        connect(m_noteEditor, &NoteEditor::imageInsertRequested, m_sessionController,
                &SessionController::submitPendingImage);
        connect(m_noteEditor, &NoteEditor::activeDocumentContentsChanged, this, [this]() {
            if (m_loadingNoteContent || m_noteEditor->isInternalFormatUpdate()) {
                return;
            }
            if (m_sessionController != nullptr && m_sessionController->activeNodeId().has_value()) {
                m_sessionController->markDirty();
            }
            if (m_sidebarWidget != nullptr) {
                m_sidebarWidget->scheduleHeadingIndexRebuild(m_noteEditor->noteDocument());
            }
        });
    }

    if (QTreeView* treeView = m_sidebarWidget->treeView();
        treeView != nullptr && treeView->selectionModel() != nullptr) {
        connect(treeView->selectionModel(), &QItemSelectionModel::currentChanged, this,
                [this](const QModelIndex& current, const QModelIndex&) {
                    if (!current.isValid() || m_sessionController == nullptr) {
                        return;
                    }
                    NodeTreeModel* model = nodeTreeModel();
                    if (model == nullptr) {
                        return;
                    }
                    const NodeId id = model->nodeIdForIndex(current);
                    if (id > 0) {
                        m_sessionController->selectNode(id);
                    }
                });
    }
}

void MainWindow::applyNoteContent(NodeId id, const NodeContent& content) {
    if (m_noteEditor == nullptr) {
        return;
    }

    auto it = m_nodeDocuments.find(id);
    if (it != m_nodeDocuments.end()) {
        // Reuse the in-memory NoteDocument so per-node Undo/Redo history is preserved (FR-13).
        m_documentLruOrder.splice(m_documentLruOrder.begin(), m_documentLruOrder, it->second.lruIt);
        it->second.lruIt = m_documentLruOrder.begin();
        const QScopedValueRollback<bool> guard(m_loadingNoteContent, true);
        m_noteEditor->setActiveNoteDocument(it->second.document.get());
    } else {
        auto doc = std::make_unique<NoteDocument>();
        NoteDocument* rawDoc = doc.get();
        m_documentLruOrder.push_front(id);
        m_nodeDocuments.emplace(id, CachedNodeDocument{
                                        .document = std::move(doc),
                                        .lruIt = m_documentLruOrder.begin(),
                                    });

        {
            const QScopedValueRollback<bool> guard(m_loadingNoteContent, true);
            m_noteEditor->setActiveNoteDocument(rawDoc);
            m_noteEditor->loadLogicalHtml(content.html);
            rawDoc->setModified(false);
        }

        // Evict the oldest inactive document when exceeding the per-node document cache cap.
        while (m_nodeDocuments.size() > kMaxCachedDocuments && m_documentLruOrder.size() > 1) {
            const NodeId oldestId = m_documentLruOrder.back();
            if (oldestId == id) {
                break;
            }
            m_documentLruOrder.pop_back();
            m_nodeDocuments.erase(oldestId);
        }
    }

    m_noteEditor->triggerVisibleImagesLoad();
    if (m_sidebarWidget != nullptr) {
        m_sidebarWidget->rebuildHeadingIndexNow(m_noteEditor->noteDocument());
    }
    if (m_mainToolbar != nullptr) {
        m_mainToolbar->syncFormatState(m_noteEditor->currentFormatState());
    }
}

void MainWindow::clearEditorContent() {
    if (m_noteEditor == nullptr) {
        return;
    }

    {
        const QScopedValueRollback<bool> guard(m_loadingNoteContent, true);
        m_noteEditor->setActiveNoteDocument(nullptr);
        if (m_noteEditor->document() != nullptr) {
            m_noteEditor->clear();
            m_noteEditor->document()->setModified(false);
        }
    }

    if (m_sidebarWidget != nullptr) {
        m_sidebarWidget->clearHeadingIndex();
    }
}

void MainWindow::clearCachedDocuments() {
    if (m_noteEditor != nullptr) {
        const QScopedValueRollback<bool> guard(m_loadingNoteContent, true);
        m_noteEditor->setActiveNoteDocument(nullptr);
    }
    m_nodeDocuments.clear();
    m_documentLruOrder.clear();
}

void MainWindow::removeCachedDocument(NodeId id) {
    auto it = m_nodeDocuments.find(id);
    if (it == m_nodeDocuments.end()) {
        return;
    }
    if (m_noteEditor != nullptr && m_noteEditor->noteDocument() == it->second.document.get()) {
        const QScopedValueRollback<bool> guard(m_loadingNoteContent, true);
        m_noteEditor->setActiveNoteDocument(nullptr);
    }
    m_documentLruOrder.erase(it->second.lruIt);
    m_nodeDocuments.erase(it);
}

void MainWindow::handleNodeInvalidated(NodeId id) {
    removeCachedDocument(id);
    if (m_sessionController == nullptr) {
        return;
    }
    const bool wasActive = (m_sessionController->activeNodeId() == id);
    m_sessionController->invalidateNode(id);
    if (wasActive && !m_sessionController->activeNodeId().has_value()) {
        clearEditorContent();
    }
}

void MainWindow::handleWorkerOperationFailed(const QString& operation, const QString& error) {
    if (m_trashDialog != nullptr && m_trashDialog->isVisible()) {
        m_trashDialog->setErrorMessage(QStringLiteral("%1: %2").arg(operation, error));
    }
    emit databaseErrorOccurred(operation, error);
}

} // namespace ste
