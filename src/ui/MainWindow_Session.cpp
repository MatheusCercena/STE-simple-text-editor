#include "app/SessionController.h"
#include "models/NodeTreeModel.h"
#include "ui/MainToolbar.h"
#include "ui/MainWindow.h"
#include "ui/NoteDocument.h"
#include "ui/NoteEditor.h"
#include "ui/SidebarWidget.h"

#include <QItemSelectionModel>
#include <QModelIndex>
#include <QScopedValueRollback>
#include <QString>
#include <QTextDocument>
#include <QTreeView>

#include <memory>
#include <utility>

namespace ste {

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
                    if (m_noteEditor->resolvePendingImage(tempToken, finalId, width, height)) {
                        m_sessionController->markDirty();
                    }
                    return;
                }
                auto it = m_nodeDocuments.find(nodeId);
                if (it != m_nodeDocuments.end() && it->second.document != nullptr) {
                    NoteEditor::resolvePendingImageInDocument(it->second.document.get(), tempToken,
                                                              finalId, width, height, false);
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
        connect(m_noteEditor, &NoteEditor::imageLoadRequested, m_sessionController,
                &SessionController::requestImageLoad);
        connect(m_sessionController, &SessionController::imageDecoded, m_noteEditor,
                &NoteEditor::applyDecodedImage);
        connect(m_sessionController, &SessionController::imageLoadFailed, m_noteEditor,
                [this](ImageId id, const QString&) { m_noteEditor->markImageLoadFailed(id); });
        connect(m_sessionController, &SessionController::imageLoadsReset, m_noteEditor,
                &NoteEditor::resetPendingImageLoadRequests);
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

} // namespace ste
