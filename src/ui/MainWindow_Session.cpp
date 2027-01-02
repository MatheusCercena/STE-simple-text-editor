#include "app/AppConfig.h"
#include "app/AppPaths.h"
#include "app/SessionController.h"
#include "models/NodeTreeModel.h"
#include "persistence/DatabaseWorker.h"
#include "persistence/SqliteConnection.h"
#include "services/ImagePipeline.h"
#include "services/PdfExporter.h"
#include "services/SpellChecker.h"
#include "ui/ImageCropDialog.h"
#include "ui/ImageZoomDialog.h"
#include "ui/MainToolbar.h"
#include "ui/MainWindow.h"
#include "ui/NoteDocument.h"
#include "ui/NoteEditor.h"
#include "ui/SettingsDialog.h"
#include "ui/SidebarWidget.h"
#include "ui/TrashDialog.h"
#include "utils/SecureBuffer.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QImage>
#include <QItemSelectionModel>
#include <QLockFile>
#include <QMessageBox>
#include <QMetaObject>
#include <QModelIndex>
#include <QPointer>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QString>
#include <QTextDocument>
#include <QThreadPool>
#include <QTreeView>
#include <QUrl>

#include <algorithm>
#include <cmath>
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
            snapshot.imageIds = m_noteEditor->noteDocument() != nullptr
                                    ? m_noteEditor->noteDocument()->referencedImageIds()
                                    : NoteDocument::extractImageIds(snapshot.html);
        }
        return snapshot;
    });

    connect(m_sessionController, &SessionController::statusChanged, m_mainToolbar,
            &MainToolbar::setSaveStatus);
    if (m_mainToolbar != nullptr) {
        connect(m_mainToolbar, &MainToolbar::newFileRequested, this,
                &MainWindow::handleNewFileRequested);
        connect(m_mainToolbar, &MainToolbar::openFileRequested, this,
                &MainWindow::handleOpenFileRequested);
        connect(m_mainToolbar, &MainToolbar::saveAsRequested, this,
                &MainWindow::handleSaveAsRequested);
        connect(m_mainToolbar, &MainToolbar::exportPdfRequested, this,
                &MainWindow::handleExportPdfRequested);
        connect(m_mainToolbar, &MainToolbar::exportDatabaseRequested, this,
                &MainWindow::handleExportDatabaseRequested);
        connect(m_mainToolbar, &MainToolbar::settingsRequested, this,
                &MainWindow::openSettingsDialog);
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
        connect(m_noteEditor, &NoteEditor::imageLoadRequested, this, [this](ImageId id) {
            if (m_sessionController == nullptr) {
                return;
            }
            QSize targetSize;
            if (m_noteEditor != nullptr && m_noteEditor->noteDocument() != nullptr) {
                const QSize logical = m_noteEditor->noteDocument()->imageDimensionsForId(id);
                if (logical.isValid()) {
                    const qreal dpr = std::max<qreal>(1.0, m_noteEditor->devicePixelRatioF());
                    targetSize =
                        QSize(std::max(1, static_cast<int>(std::ceil(logical.width() * dpr))),
                              std::max(1, static_cast<int>(std::ceil(logical.height() * dpr))));
                }
            }
            m_sessionController->requestImageLoadScaled(id, targetSize);
        });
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
    QThreadPool* pool = (m_sessionController != nullptr) ? m_sessionController->imageWorkPool()
                                                         : QThreadPool::globalInstance();
    pool->start([self, action, webpBlob]() {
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

QString MainWindow::activeDatabasePath() const {
    return m_activeDbPath;
}

bool MainWindow::isActiveDatabaseEncrypted() const noexcept {
    return m_hasOpenDatabase && m_activeDbEncrypted;
}

QString MainWindow::defaultVaultDirectory() {
    return AppPaths::resolve().defaultVaultsDir();
}

void MainWindow::setSaveFileCallback(SaveFileCallback callback) {
    m_saveFileCallback = std::move(callback);
}

void MainWindow::setOpenFileCallback(OpenFileCallback callback) {
    m_openFileCallback = std::move(callback);
}

void MainWindow::setPasswordCallback(PasswordCallback callback) {
    m_passwordCallback = std::move(callback);
}

void MainWindow::setEncryptionChoiceCallback(EncryptionChoiceCallback callback) {
    m_encryptionChoiceCallback = std::move(callback);
}

void MainWindow::setVaultLocationChoiceCallback(VaultLocationChoiceCallback callback) {
    m_vaultLocationChoiceCallback = std::move(callback);
}

void MainWindow::setPersistLastDatabasePath(bool enabled) {
    m_persistLastDatabasePath = enabled;
}

void MainWindow::setDefaultVaultDirectoryOverride(const QString& dirPath) {
    m_defaultVaultDirOverride = dirPath;
}

QString MainWindow::effectiveDefaultVaultDirectory() const {
    if (!m_defaultVaultDirOverride.trimmed().isEmpty()) {
        return m_defaultVaultDirOverride;
    }
    if (m_appPaths.has_value() && !m_appPaths->defaultVaultsDir().isEmpty()) {
        return m_appPaths->defaultVaultsDir();
    }
    return defaultVaultDirectory();
}

QString MainWindow::readLastDatabasePath() const {
    if (!m_persistLastDatabasePath || m_appConfig == nullptr) {
        return QString{};
    }
    return m_appConfig->lastVaultPath();
}

void MainWindow::saveLastDatabasePath(const QString& dbPath) const {
    if (!m_persistLastDatabasePath || m_appConfig == nullptr || dbPath.trimmed().isEmpty()) {
        return;
    }
    m_appConfig->setLastVaultPath(dbPath);
}

std::shared_ptr<SecureBuffer> MainWindow::requestPassword(PasswordDialog::Mode mode,
                                                          const QString& dbPath,
                                                          const QString& errorMessage) {
    if (m_passwordCallback) {
        return m_passwordCallback(mode, dbPath, errorMessage);
    }
    PasswordDialog dialog(mode, this);
    if (!errorMessage.isEmpty()) {
        dialog.setErrorMessage(errorMessage);
    }
    if (dialog.exec() != QDialog::Accepted) {
        return nullptr;
    }
    return dialog.takePassphrase();
}

MainWindow::EncryptionChoice MainWindow::promptEncryptionChoice(const QString& title,
                                                                const QString& message) {
    if (m_encryptionChoiceCallback) {
        return m_encryptionChoiceCallback(title, message);
    }

    QMessageBox box(this);
    box.setWindowTitle(title);
    box.setText(message);
    box.setStyleSheet(QStringLiteral(
        "QMessageBox { background-color: #000000; color: #FFFFFF; }"
        "QLabel { color: #E0E0E0; }"
        "QPushButton { background-color: #1A1A1A; color: #FFFFFF; border: 1px solid #333333; "
        "padding: 6px 14px; border-radius: 3px; }"
        "QPushButton:hover { background-color: #2A2A2A; }"));

    QPushButton* encryptBtn = box.addButton(tr("Encrypt with Password"), QMessageBox::AcceptRole);
    QPushButton* plainBtn = box.addButton(tr("Keep Without Password"), QMessageBox::ActionRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(encryptBtn);

    box.exec();
    if (box.clickedButton() == encryptBtn) {
        return EncryptionChoice::WithPassword;
    }
    if (box.clickedButton() == plainBtn) {
        return EncryptionChoice::WithoutPassword;
    }
    return EncryptionChoice::Cancel;
}

MainWindow::VaultLocationChoice MainWindow::promptVaultLocationChoice(const QString& defaultDir,
                                                                      const QString& message) {
    if (m_vaultLocationChoiceCallback) {
        return m_vaultLocationChoiceCallback(defaultDir, message);
    }

    QMessageBox box(this);
    box.setWindowTitle(tr("Choose Save Location"));
    box.setText(message);
    box.setStyleSheet(QStringLiteral(
        "QMessageBox { background-color: #000000; color: #FFFFFF; }"
        "QLabel { color: #E0E0E0; }"
        "QPushButton { background-color: #1A1A1A; color: #FFFFFF; border: 1px solid #333333; "
        "padding: 6px 14px; border-radius: 3px; }"
        "QPushButton:hover { background-color: #2A2A2A; }"));

    QPushButton* defaultBtn = box.addButton(tr("Use Default Folder"), QMessageBox::AcceptRole);
    QPushButton* customBtn = box.addButton(tr("Choose Custom Folder..."), QMessageBox::ActionRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(defaultBtn);

    box.exec();
    if (box.clickedButton() == defaultBtn) {
        return VaultLocationChoice::DefaultFolder;
    }
    if (box.clickedButton() == customBtn) {
        return VaultLocationChoice::CustomFolder;
    }
    return VaultLocationChoice::Cancel;
}

void MainWindow::initializeStartupVault() {
    if (!m_databaseWorker) {
        return;
    }

    loadPersistedPreferences();

    const QString lastPath = readLastDatabasePath();
    if (!lastPath.isEmpty() && QFileInfo::exists(lastPath)) {
        openExistingVault(lastPath);
        return;
    }

    runNewVaultWizard(true);
}

void MainWindow::loadPersistedPreferences() {
    if (!m_persistLastDatabasePath || m_appConfig == nullptr) {
        return;
    }
    m_trashRetentionDays = m_appConfig->trashRetentionDays();
    m_maxBackups = m_appConfig->maxBackups();
    m_defaultPasteMode = m_appConfig->defaultPasteMode();
    m_pasteNoticeShown = m_appConfig->pasteNoticeShown();
    if (m_noteEditor != nullptr) {
        m_noteEditor->setPasteMode(m_defaultPasteMode);
        m_noteEditor->setPasteNoticeShown(m_pasteNoticeShown);
    }
    const QString savedLocale = m_appConfig->spellCheckLanguage();
    if (!savedLocale.isEmpty()) {
        m_spellLocale = savedLocale;
    }
}

SettingsDialog* MainWindow::settingsDialog() const noexcept {
    return m_settingsDialog.data();
}

int MainWindow::trashRetentionDays() const noexcept {
    return m_trashRetentionDays;
}

int MainWindow::maxBackups() const noexcept {
    return m_maxBackups;
}

PasteMode MainWindow::defaultPasteMode() const noexcept {
    return m_defaultPasteMode;
}

bool MainWindow::pasteNoticeShown() const noexcept {
    return m_pasteNoticeShown;
}

QString MainWindow::selectedSpellLocale() const {
    return m_spellLocale;
}

void MainWindow::openSettingsDialog() {
    QString currentLocale = m_spellLocale;
    if (currentLocale.isEmpty() && m_noteEditor != nullptr &&
        m_noteEditor->spellChecker() != nullptr) {
        const QString dicPath = m_noteEditor->spellChecker()->dicPath();
        if (!dicPath.isEmpty()) {
            currentLocale = QFileInfo(dicPath).completeBaseName();
        }
    }

    SettingsDialog::Options options;
    options.hasOpenDatabase = m_hasOpenDatabase;
    options.isEncrypted = m_activeDbEncrypted;
    options.activeDatabasePath = m_activeDbPath;
    options.defaultPasteMode = m_defaultPasteMode;
    options.currentSpellLocale = currentLocale;
    options.trashRetentionDays = m_trashRetentionDays;
    options.maxBackups = m_maxBackups;

    if (m_settingsDialog == nullptr) {
        m_settingsDialog = new SettingsDialog(options, this);
        m_settingsDialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(m_settingsDialog, &SettingsDialog::passwordChangeRequested, this,
                &MainWindow::requestPasswordChange);
        connect(m_settingsDialog, &SettingsDialog::lockSessionRequested, this,
                &MainWindow::lockSession);
        connect(m_settingsDialog, &SettingsDialog::pasteModeChanged, this,
                &MainWindow::setDefaultPasteMode);
        connect(m_settingsDialog, &SettingsDialog::spellLanguageSelected, this,
                &MainWindow::setSpellCheckLanguage);
        connect(m_settingsDialog, &SettingsDialog::trashRetentionDaysChanged, this,
                &MainWindow::setTrashRetentionDays);
        connect(m_settingsDialog, &SettingsDialog::maxBackupsChanged, this,
                &MainWindow::setMaxBackups);
    } else {
        m_settingsDialog->setDatabaseState(m_hasOpenDatabase, m_activeDbEncrypted, m_activeDbPath);
        m_settingsDialog->setPasteMode(m_defaultPasteMode);
        m_settingsDialog->setSecurityStatus(QString{}, false);
    }

    m_settingsDialog->show();
    m_settingsDialog->raise();
    m_settingsDialog->activateWindow();
}

void MainWindow::lockSession() {
    closeCurrentVault();
    m_pendingVaultLock.reset();
    m_pendingOpenDbPath.reset();
    m_pendingOpenIsEncrypted = false;
    m_pendingOpenAllowPasswordRetry = false;

    if (m_trashDialog != nullptr) {
        m_trashDialog->setTrashNodes({});
        m_trashDialog->close();
    }
    if (m_settingsDialog != nullptr) {
        m_settingsDialog->setDatabaseState(false, false, QString{});
        m_settingsDialog->setSecurityStatus(tr("Session locked."), false);
    }

    emit sessionLocked();
}

void MainWindow::requestPasswordChange(std::shared_ptr<SecureBuffer> newPassphrase) {
    if (!m_databaseWorker || !m_hasOpenDatabase) {
        if (newPassphrase) {
            newPassphrase->clear();
        }
        const QString error = QStringLiteral("No database is currently open.");
        if (m_settingsDialog != nullptr) {
            m_settingsDialog->setSecurityStatus(error, true);
        }
        emit passwordChanged(false, error);
        emit databaseErrorOccurred(QStringLiteral("changePassword"), error);
        return;
    }

    if (!newPassphrase || newPassphrase->view().empty()) {
        const QString error = QStringLiteral("New password cannot be empty.");
        if (m_settingsDialog != nullptr) {
            m_settingsDialog->setSecurityStatus(error, true);
        }
        emit passwordChanged(false, error);
        emit databaseErrorOccurred(QStringLiteral("changePassword"), error);
        return;
    }

    DatabaseWorker* target = m_databaseWorker.data();
    QMetaObject::invokeMethod(
        target, [target, newPassphrase]() { target->rekeyDatabase(newPassphrase); },
        Qt::QueuedConnection);
}

void MainWindow::handleDatabaseRekeyed(bool ok, const QString& error) {
    if (ok) {
        m_activeDbEncrypted = true;
        if (m_settingsDialog != nullptr) {
            m_settingsDialog->setDatabaseState(m_hasOpenDatabase, m_activeDbEncrypted,
                                               m_activeDbPath);
            m_settingsDialog->setSecurityStatus(tr("Password updated successfully."), false);
        }
        emit passwordChanged(true, QString{});
        return;
    }

    if (m_settingsDialog != nullptr) {
        m_settingsDialog->setSecurityStatus(error, true);
    }
    emit passwordChanged(false, error);
    emit databaseErrorOccurred(QStringLiteral("changePassword"), error);
}

void MainWindow::setSpellCheckLanguage(const QString& locale, const QString& affPath,
                                       const QString& dicPath) {
    m_spellLocale = locale;
    if (m_persistLastDatabasePath && m_appConfig != nullptr && !locale.trimmed().isEmpty()) {
        m_appConfig->setSpellCheckLanguage(locale);
    }
    if (m_noteEditor != nullptr && m_noteEditor->spellChecker() != nullptr && !affPath.isEmpty() &&
        !dicPath.isEmpty()) {
        SpellChecker* checker = m_noteEditor->spellChecker();
        checker->loadDictionary(affPath, dicPath);
        if (checker->isEnabled()) {
            checker->rehighlight();
        }
    }
}

void MainWindow::setDefaultPasteMode(PasteMode mode) {
    m_defaultPasteMode = mode;
    if (m_noteEditor != nullptr) {
        m_noteEditor->setPasteMode(mode);
    }
    if (m_persistLastDatabasePath && m_appConfig != nullptr) {
        m_appConfig->setDefaultPasteMode(mode);
    }
}

void MainWindow::setTrashRetentionDays(int days) {
    m_trashRetentionDays =
        std::clamp(days, AppConfig::kTrashRetentionDaysMin, AppConfig::kTrashRetentionDaysMax);
    if (m_persistLastDatabasePath && m_appConfig != nullptr) {
        m_appConfig->setTrashRetentionDays(m_trashRetentionDays);
    }
}

void MainWindow::setMaxBackups(int count) {
    m_maxBackups = std::clamp(count, AppConfig::kMaxBackupsMin, AppConfig::kMaxBackupsMax);
    if (m_persistLastDatabasePath && m_appConfig != nullptr) {
        m_appConfig->setMaxBackups(m_maxBackups);
    }
}

void MainWindow::closeCurrentVault() {
    if (m_sessionController != nullptr) {
        m_sessionController->flushNow();
        m_sessionController->clearSession();
    }

    clearCachedDocuments();
    clearEditorContent();
    m_globalSearchHits.clear();
    m_globalSearchHits.shrink_to_fit();
    m_currentGlobalHitIndex = -1;
    m_pendingSearchTargetNodeId.reset();
    m_pendingTargetInNodeIndex = 0;

    if (m_sidebarWidget != nullptr) {
        m_sidebarWidget->clearNodeClipboard();
    }
    if (NodeTreeModel* model = nodeTreeModel(); model != nullptr) {
        model->resetFromMetadata({});
    }

    if (m_databaseWorker && m_hasOpenDatabase) {
        const bool createBackup =
            m_appPaths.has_value() && !m_appPaths->backupsDir().isEmpty() && m_maxBackups > 0;
        const int maxBackups = m_maxBackups;
        const QString backupDir = createBackup ? m_appPaths->backupsDir() : QString{};
        DatabaseWorker* target = m_databaseWorker.data();
        QMetaObject::invokeMethod(
            target,
            [target, createBackup, maxBackups, backupDir]() {
                target->closeDatabase(createBackup, maxBackups, backupDir);
            },
            Qt::QueuedConnection);
    }

    m_vaultLock.reset();
    m_activeDbPath.clear();
    m_hasOpenDatabase = false;
    m_activeDbEncrypted = false;
    updateWindowTitle();
}

void MainWindow::runNewVaultWizard(bool isInitialSetup) {
    if (!m_databaseWorker) {
        const QString error = QStringLiteral("Database worker is not available.");
        emit vaultOpened(false, QString{}, error);
        emit databaseErrorOccurred(QStringLiteral("newFile"), error);
        return;
    }

    const QString encTitle =
        isInitialSetup ? tr("Welcome to Simple Text Editor") : tr("Create New Notebook");
    const QString encMessage =
        tr("Would you like to encrypt your notebook database with a password "
           "(minimum 4 characters), or keep it without a password?\n\n"
           "You can change this later anytime in Settings \u2192 Encrypt vault with password.");
    const EncryptionChoice encChoice = promptEncryptionChoice(encTitle, encMessage);
    if (encChoice == EncryptionChoice::Cancel) {
        return;
    }

    std::shared_ptr<SecureBuffer> passphrase;
    if (encChoice == EncryptionChoice::WithPassword) {
        passphrase = requestPassword(PasswordDialog::Mode::Create, QString{}, QString{});
        if (!passphrase || passphrase->view().empty()) {
            return;
        }
    }

    const QString defaultDir = effectiveDefaultVaultDirectory();
    const QString locMessage =
        tr("Where would you like to save your notebook database?\n\n"
           "Default folder:\n%1\n\n"
           "You can move your saved .db file anywhere later. By default, the application "
           "automatically opens the last database you used.")
            .arg(defaultDir);
    const VaultLocationChoice locChoice = promptVaultLocationChoice(defaultDir, locMessage);
    if (locChoice == VaultLocationChoice::Cancel) {
        return;
    }

    QString targetPath;
    if (locChoice == VaultLocationChoice::DefaultFolder) {
        QDir dir(defaultDir);
        if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
            const QString error =
                QStringLiteral("Failed to create default vault directory: ") + defaultDir;
            emit vaultOpened(false, defaultDir, error);
            emit databaseErrorOccurred(QStringLiteral("newFile"), error);
            return;
        }
        targetPath = dir.filePath(QStringLiteral("notebook.db"));
        if (QFileInfo::exists(targetPath)) {
            for (int suffix = 2; suffix < 10'000; ++suffix) {
                const QString candidate =
                    dir.filePath(QStringLiteral("notebook-%1.db").arg(suffix));
                if (!QFileInfo::exists(candidate)) {
                    targetPath = candidate;
                    break;
                }
            }
        }
    } else {
        const QString title = tr("Create New Notebook");
        const QString defaultFileName = QStringLiteral("notebook.db");
        const QString filter = tr("SQLCipher Database (*.db)");
        targetPath = m_saveFileCallback
                         ? m_saveFileCallback(title, defaultFileName, filter)
                         : QFileDialog::getSaveFileName(
                               this, title, QDir(defaultDir).filePath(defaultFileName), filter);
        if (targetPath.trimmed().isEmpty()) {
            return;
        }
        if (!targetPath.endsWith(QLatin1StringView(".db"), Qt::CaseInsensitive)) {
            targetPath += QStringLiteral(".db");
        }
    }

    closeCurrentVault();

    auto lock = std::make_unique<SingleInstanceLock>();
    const Result<bool> lockResult = lock->acquire(targetPath);
    if (!lockResult.ok()) {
        const QString error = lockResult.error.isEmpty()
                                  ? QStringLiteral("Database is already open in another instance.")
                                  : lockResult.error;
        emit vaultOpened(false, targetPath, error);
        emit databaseErrorOccurred(QStringLiteral("newFile"), error);
        return;
    }

    // Overwriting an existing file for a new vault starts from a clean database.
    QFile::remove(targetPath);
    QFile::remove(targetPath + QStringLiteral("-wal"));
    QFile::remove(targetPath + QStringLiteral("-shm"));

    m_pendingVaultLock = std::move(lock);
    m_pendingOpenDbPath = targetPath;
    m_pendingOpenIsEncrypted = (passphrase != nullptr);
    m_pendingOpenAllowPasswordRetry = false;

    DatabaseWorker* target = m_databaseWorker.data();
    const int retentionDays = m_trashRetentionDays;
    QMetaObject::invokeMethod(
        target,
        [target, targetPath, passphrase, retentionDays]() {
            target->openDatabase(targetPath, passphrase, retentionDays, true);
        },
        Qt::QueuedConnection);
}

void MainWindow::openExistingVault(const QString& targetPath) {
    if (!m_databaseWorker) {
        const QString error = QStringLiteral("Database worker is not available.");
        emit vaultOpened(false, QString{}, error);
        emit databaseErrorOccurred(QStringLiteral("openFile"), error);
        return;
    }

    if (!QFileInfo::exists(targetPath)) {
        const QString error = QStringLiteral("Database file does not exist.");
        emit vaultOpened(false, targetPath, error);
        emit databaseErrorOccurred(QStringLiteral("openFile"), error);
        return;
    }

    const QString canonicalTarget = QFileInfo(targetPath).canonicalFilePath();
    const QString canonicalActive =
        m_activeDbPath.isEmpty() ? QString{} : QFileInfo(m_activeDbPath).canonicalFilePath();
    const bool reopeningSameFile = !canonicalActive.isEmpty() && !canonicalTarget.isEmpty() &&
                                   canonicalTarget == canonicalActive;

    std::unique_ptr<SingleInstanceLock> lock;
    if (!reopeningSameFile) {
        lock = std::make_unique<SingleInstanceLock>();
        const Result<bool> lockResult = lock->acquire(targetPath);
        if (!lockResult.ok()) {
            const QString error =
                lockResult.error.isEmpty()
                    ? QStringLiteral("Database is already open in another instance.")
                    : lockResult.error;
            emit vaultOpened(false, targetPath, error);
            emit databaseErrorOccurred(QStringLiteral("openFile"), error);
            return;
        }
    }

    const bool encrypted = SqliteConnection::isEncryptedDatabaseFile(targetPath);
    std::shared_ptr<SecureBuffer> passphrase;
    if (encrypted) {
        passphrase = requestPassword(PasswordDialog::Mode::Open, targetPath, QString{});
        if (!passphrase || passphrase->view().empty()) {
            return;
        }
    }

    closeCurrentVault();

    if (reopeningSameFile) {
        lock = std::make_unique<SingleInstanceLock>();
        const Result<bool> lockResult = lock->acquire(targetPath);
        if (!lockResult.ok()) {
            const QString error =
                lockResult.error.isEmpty()
                    ? QStringLiteral("Database is already open in another instance.")
                    : lockResult.error;
            emit vaultOpened(false, targetPath, error);
            emit databaseErrorOccurred(QStringLiteral("openFile"), error);
            return;
        }
    }

    m_pendingVaultLock = std::move(lock);
    m_pendingOpenDbPath = targetPath;
    m_pendingOpenIsEncrypted = encrypted;
    m_pendingOpenAllowPasswordRetry = encrypted;

    DatabaseWorker* target = m_databaseWorker.data();
    const int retentionDays = m_trashRetentionDays;
    QMetaObject::invokeMethod(
        target,
        [target, targetPath, passphrase, retentionDays]() {
            target->openDatabase(targetPath, passphrase, retentionDays, false);
        },
        Qt::QueuedConnection);
}

void MainWindow::handleNewFileRequested() {
    runNewVaultWizard(false);
}

void MainWindow::handleOpenFileRequested() {
    if (!m_databaseWorker) {
        const QString error = QStringLiteral("Database worker is not available.");
        emit vaultOpened(false, QString{}, error);
        emit databaseErrorOccurred(QStringLiteral("openFile"), error);
        return;
    }

    const QString title = tr("Open Notebook");
    const QString filter = tr("SQLCipher Database (*.db)");
    const QString targetPath = m_openFileCallback
                                   ? m_openFileCallback(title, filter)
                                   : QFileDialog::getOpenFileName(this, title, QString{}, filter);
    if (targetPath.trimmed().isEmpty()) {
        return;
    }

    openExistingVault(targetPath);
}

void MainWindow::handleSaveAsRequested() {
    if (!m_databaseWorker || !m_hasOpenDatabase) {
        const QString error = QStringLiteral("No database is currently open.");
        emit databaseExportCompleted(false, QString{}, error);
        emit databaseErrorOccurred(QStringLiteral("saveAs"), error);
        return;
    }

    const EncryptionChoice encChoice = promptEncryptionChoice(
        tr("Save Notebook As"),
        tr("Do you want to save this notebook copy encrypted with a password "
           "(minimum 4 characters), or without a password?"));
    if (encChoice == EncryptionChoice::Cancel) {
        return;
    }

    std::shared_ptr<SecureBuffer> targetPassphrase;
    if (encChoice == EncryptionChoice::WithPassword) {
        targetPassphrase = requestPassword(PasswordDialog::Mode::Create, QString{}, QString{});
        if (!targetPassphrase || targetPassphrase->view().empty()) {
            return;
        }
    }

    const QString title = tr("Save Notebook As");
    QString defaultFileName = QStringLiteral("notebook.db");
    if (!m_activeDbPath.isEmpty()) {
        defaultFileName = QFileInfo(m_activeDbPath).fileName();
    }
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
                emit databaseErrorOccurred(QStringLiteral("saveAs"), error);
            }
        },
        Qt::AutoConnection);

    QMetaObject::invokeMethod(
        target,
        [target, targetPath, targetPassphrase]() {
            target->saveDatabaseAs(targetPath, targetPassphrase);
        },
        Qt::QueuedConnection);
}

void MainWindow::handleDatabaseOpened(bool ok, const QString& error,
                                      std::vector<NodeMeta> activeNodes) {
    if (!m_pendingOpenDbPath.has_value()) {
        m_hasOpenDatabase = ok;
        emit vaultOpened(ok, m_activeDbPath, error);
        return;
    }

    const QString dbPath = *m_pendingOpenDbPath;
    const bool isEncrypted = m_pendingOpenIsEncrypted;
    const bool allowRetry = m_pendingOpenAllowPasswordRetry;
    m_pendingOpenDbPath.reset();
    m_pendingOpenIsEncrypted = false;
    m_pendingOpenAllowPasswordRetry = false;

    if (!ok) {
        m_hasOpenDatabase = false;
        m_activeDbEncrypted = false;
        m_activeDbPath.clear();
        updateWindowTitle();
        emit vaultOpened(false, dbPath, error);
        emit databaseErrorOccurred(QStringLiteral("openDatabase"), error);

        if (allowRetry && isEncrypted && m_databaseWorker) {
            std::shared_ptr<SecureBuffer> retryPass = requestPassword(
                PasswordDialog::Mode::Open, dbPath, tr("Incorrect password. Please try again."));
            if (retryPass && !retryPass->view().empty()) {
                m_pendingOpenDbPath = dbPath;
                m_pendingOpenIsEncrypted = true;
                m_pendingOpenAllowPasswordRetry = true;
                DatabaseWorker* target = m_databaseWorker.data();
                const int retentionDays = m_trashRetentionDays;
                QMetaObject::invokeMethod(
                    target,
                    [target, dbPath, retryPass, retentionDays]() {
                        target->openDatabase(dbPath, retryPass, retentionDays, false);
                    },
                    Qt::QueuedConnection);
                return;
            }
        }

        m_pendingVaultLock.reset();
        return;
    }

    m_vaultLock = std::move(m_pendingVaultLock);
    m_activeDbPath = dbPath;
    m_hasOpenDatabase = true;
    m_activeDbEncrypted = isEncrypted;
    updateWindowTitle();
    saveLastDatabasePath(m_activeDbPath);

    if (m_settingsDialog != nullptr) {
        m_settingsDialog->setDatabaseState(true, m_activeDbEncrypted, m_activeDbPath);
    }

    if (m_sessionController != nullptr) {
        m_sessionController->startSession();
    }

    if (NodeTreeModel* model = nodeTreeModel(); model != nullptr) {
        model->resetFromMetadata(std::move(activeNodes));
        const QModelIndex firstIdx = model->index(0, 0);
        if (firstIdx.isValid() && sidebarTreeView() != nullptr &&
            sidebarTreeView()->selectionModel() != nullptr) {
            sidebarTreeView()->selectionModel()->setCurrentIndex(
                firstIdx, QItemSelectionModel::ClearAndSelect);
        } else {
            clearEditorContent();
        }
    }

    emit vaultOpened(true, m_activeDbPath, QString{});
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
