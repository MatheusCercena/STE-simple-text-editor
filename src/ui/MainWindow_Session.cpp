#include "app/SessionController.h"
#include "models/NodeTreeModel.h"
#include "persistence/DatabaseWorker.h"
#include "services/ImagePipeline.h"
#include "services/PdfExporter.h"
#include "ui/ImageCropDialog.h"
#include "ui/ImageZoomDialog.h"
#include "ui/MainToolbar.h"
#include "ui/MainWindow.h"
#include "ui/NoteDocument.h"
#include "ui/NoteEditor.h"
#include "ui/SidebarWidget.h"

#include <QByteArray>
#include <QFileDialog>
#include <QImage>
#include <QItemSelectionModel>
#include <QMetaObject>
#include <QModelIndex>
#include <QPointer>
#include <QScopedValueRollback>
#include <QString>
#include <QTextDocument>
#include <QThreadPool>
#include <QTreeView>
#include <QUrl>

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
    if (m_mainToolbar != nullptr) {
        connect(m_mainToolbar, &MainToolbar::exportPdfRequested, this,
                &MainWindow::handleExportPdfRequested);
        connect(m_mainToolbar, &MainToolbar::exportDatabaseRequested, this,
                &MainWindow::handleExportDatabaseRequested);
    }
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
        connect(m_noteEditor, &NoteEditor::imageZoomRequested, this,
                [this](int docPosition, ImageId id) {
                    handleImageActionRequest(ImageActionKind::Zoom, docPosition, id);
                });
        connect(m_noteEditor, &NoteEditor::imageEditRequested, this,
                [this](int docPosition, ImageId id) {
                    handleImageActionRequest(ImageActionKind::Edit, docPosition, id);
                });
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
    applyActiveSearchToCurrentDocument(id);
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
    m_pendingImageAction.reset();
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

void MainWindow::handleImageActionRequest(ImageActionKind kind, int docPosition, ImageId imageId) {
    if (m_noteEditor == nullptr || imageId <= 0) {
        return;
    }

    NoteDocument* doc = m_noteEditor->noteDocument();
    if (doc != nullptr && doc->hasDecodedImage(imageId)) {
        const QUrl url(QStringLiteral("db://img/%1").arg(imageId));
        const QImage cached =
            qvariant_cast<QImage>(doc->resource(QTextDocument::ImageResource, url));
        if (!cached.isNull()) {
            if (kind == ImageActionKind::Zoom) {
                openImageZoomDialog(cached);
            } else {
                openImageCropDialog(docPosition, cached);
            }
            return;
        }
    }

    if (!m_databaseWorker) {
        return;
    }

    m_pendingImageAction = PendingImageAction{
        .kind = kind,
        .docPosition = docPosition,
        .imageId = imageId,
        .document = QPointer<NoteDocument>(doc),
    };

    DatabaseWorker* target = m_databaseWorker.data();
    QMetaObject::invokeMethod(
        target, [target, imageId]() { target->fetchImageBlob(imageId); }, Qt::QueuedConnection);
}

void MainWindow::handleImageBlobLoadedForAction(ImageId imageId, const QByteArray& webpBlob) {
    if (!m_pendingImageAction.has_value() || m_pendingImageAction->imageId != imageId) {
        return;
    }

    const PendingImageAction action = *m_pendingImageAction;
    m_pendingImageAction.reset();

    if (webpBlob.isEmpty()) {
        emit databaseErrorOccurred(QStringLiteral("loadImage"),
                                   QStringLiteral("Image BLOB is empty or missing."));
        return;
    }

    QPointer<MainWindow> self(this);
    QThreadPool::globalInstance()->start([self, action, webpBlob]() {
        const Result<QImage> decoded = ImagePipeline::decodeWebP(webpBlob);
        QMetaObject::invokeMethod(
            self,
            [self, action, decoded]() {
                if (!self) {
                    return;
                }
                if (!decoded.ok() || decoded.value->isNull()) {
                    emit self->databaseErrorOccurred(
                        QStringLiteral("decodeImage"),
                        decoded.error.isEmpty() ? QStringLiteral("Failed to decode WebP image.")
                                                : decoded.error);
                    return;
                }

                if (self->m_noteEditor != nullptr && action.document != nullptr &&
                    self->m_noteEditor->noteDocument() == action.document) {
                    self->m_noteEditor->applyDecodedImage(action.imageId, *decoded.value);
                }

                if (action.kind == ImageActionKind::Zoom) {
                    self->openImageZoomDialog(*decoded.value);
                } else if (self->m_noteEditor != nullptr &&
                           self->m_noteEditor->noteDocument() == action.document) {
                    self->openImageCropDialog(action.docPosition, *decoded.value);
                }
            },
            Qt::QueuedConnection);
    });
}

void MainWindow::openImageZoomDialog(const QImage& image) {
    if (image.isNull()) {
        return;
    }
    auto* dialog = new ImageZoomDialog(image, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

void MainWindow::openImageCropDialog(int docPosition, const QImage& image) {
    if (image.isNull() || m_noteEditor == nullptr) {
        return;
    }
    ImageCropDialog dialog(image, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const QImage cropped = dialog.croppedImage();
    if (!cropped.isNull()) {
        m_noteEditor->replaceInlineImage(docPosition, cropped);
    }
}

void MainWindow::setSaveFileCallback(SaveFileCallback callback) {
    m_saveFileCallback = std::move(callback);
}

void MainWindow::handleExportPdfRequested() {
    const bool hasActiveNode =
        (m_sessionController != nullptr && m_sessionController->activeNodeId().has_value());
    if (m_noteEditor == nullptr || m_noteEditor->document() == nullptr ||
        (!hasActiveNode && m_noteEditor->document()->isEmpty())) {
        const QString error = QStringLiteral("No active document to export.");
        emit pdfExportCompleted(false, QString{}, error);
        emit databaseErrorOccurred(QStringLiteral("exportPdf"), error);
        return;
    }

    QString defaultFileName = QStringLiteral("note.pdf");
    if (m_sidebarWidget != nullptr && m_sidebarWidget->treeView() != nullptr) {
        const QModelIndex current = m_sidebarWidget->treeView()->currentIndex();
        if (current.isValid()) {
            QString title = current.data(Qt::DisplayRole).toString().trimmed();
            title.replace(QLatin1Char('/'), QLatin1Char('_'));
            title.replace(QLatin1Char('\\'), QLatin1Char('_'));
            if (!title.isEmpty()) {
                defaultFileName = title + QStringLiteral(".pdf");
            }
        }
    }

    const QString title = tr("Export Note to PDF");
    const QString filter = tr("PDF Files (*.pdf)");
    QString targetPath = m_saveFileCallback
                             ? m_saveFileCallback(title, defaultFileName, filter)
                             : QFileDialog::getSaveFileName(this, title, defaultFileName, filter);
    if (targetPath.trimmed().isEmpty()) {
        return;
    }
    if (!targetPath.endsWith(QLatin1StringView(".pdf"), Qt::CaseInsensitive)) {
        targetPath += QStringLiteral(".pdf");
    }

    const Result<bool> result = PdfExporter::exportNodeToPdf(*m_noteEditor->document(), targetPath);
    if (!result.ok()) {
        emit pdfExportCompleted(false, QString{}, result.error);
        emit databaseErrorOccurred(QStringLiteral("exportPdf"), result.error);
        return;
    }

    emit pdfExportCompleted(true, targetPath, QString{});
}

void MainWindow::handleExportDatabaseRequested() {
    if (!m_databaseWorker) {
        const QString error = QStringLiteral("No database is currently open.");
        emit databaseExportCompleted(false, QString{}, error);
        emit databaseErrorOccurred(QStringLiteral("exportDatabase"), error);
        return;
    }

    const QString title = tr("Export Database");
    const QString defaultFileName = QStringLiteral("notes-export.db");
    const QString filter = tr("SQLCipher Database (*.db)");
    QString targetPath = m_saveFileCallback
                             ? m_saveFileCallback(title, defaultFileName, filter)
                             : QFileDialog::getSaveFileName(this, title, defaultFileName, filter);
    if (targetPath.trimmed().isEmpty()) {
        return;
    }
    if (!targetPath.endsWith(QLatin1StringView(".db"), Qt::CaseInsensitive)) {
        targetPath += QStringLiteral(".db");
    }

    if (m_sessionController != nullptr) {
        m_sessionController->flushNow();
    }

    if (m_exportResultConnection) {
        disconnect(m_exportResultConnection);
    }

    DatabaseWorker* target = m_databaseWorker.data();
    m_exportResultConnection = connect(
        target, &DatabaseWorker::databaseExported, this,
        [this](bool ok, const QString& exportedPath, const QString& error) {
            if (m_exportResultConnection) {
                disconnect(m_exportResultConnection);
            }
            emit databaseExportCompleted(ok, exportedPath, error);
            if (!ok) {
                emit databaseErrorOccurred(QStringLiteral("exportDatabase"), error);
            }
        },
        Qt::AutoConnection);

    QMetaObject::invokeMethod(
        target, [target, targetPath]() { target->exportDatabase(targetPath); },
        Qt::QueuedConnection);
}

} // namespace ste
