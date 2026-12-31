#include "persistence/DatabaseWorker.h"

#include "app/WelcomeContent.h"
#include "persistence/BackupService.h"
#include "services/DatabaseExporter.h"
#include "utils/MemoryTuning.h"
#include "utils/PlatformFs.h"
#include "utils/SecureBuffer.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QMetaType>

#include <exception>
#include <mutex>
#include <unordered_set>
#include <utility>

namespace ste {

namespace {

struct PassphraseWiper {
    std::shared_ptr<SecureBuffer>& buffer;

    ~PassphraseWiper() noexcept {
        if (buffer) {
            buffer->clear();
        }
    }
};

} // namespace

DatabaseWorker::DatabaseWorker(QObject* parent) : QObject(parent), m_repo(m_connection) {
    registerMetaTypes();
}

DatabaseWorker::~DatabaseWorker() {
    if (m_connection.isOpen()) {
        m_connection.close();
    }
}

void DatabaseWorker::registerMetaTypes() {
    static std::once_flag once;
    std::call_once(once, []() {
        qRegisterMetaType<ste::NodeId>("ste::NodeId");
        qRegisterMetaType<std::optional<ste::NodeId>>("std::optional<ste::NodeId>");
        qRegisterMetaType<ste::ImageId>("ste::ImageId");
        qRegisterMetaType<ste::NodeMeta>("ste::NodeMeta");
        qRegisterMetaType<std::vector<ste::NodeMeta>>("std::vector<ste::NodeMeta>");
        qRegisterMetaType<ste::NodeContent>("ste::NodeContent");
        qRegisterMetaType<ste::EncodedImage>("ste::EncodedImage");
        qRegisterMetaType<std::vector<ste::ImageId>>("std::vector<ste::ImageId>");
        qRegisterMetaType<ste::SearchHit>("ste::SearchHit");
        qRegisterMetaType<std::vector<ste::SearchHit>>("std::vector<ste::SearchHit>");
        qRegisterMetaType<std::shared_ptr<ste::SecureBuffer>>("std::shared_ptr<ste::SecureBuffer>");
    });
}

void DatabaseWorker::openDatabase(const QString& path, std::shared_ptr<SecureBuffer> passphrase,
                                  int trashRetentionDays, bool seedWelcomeIfEmpty) {
    PassphraseWiper wiper{passphrase};

    try {
        if (m_connection.isOpen()) {
            m_connection.close();
            m_dbPath.clear();
        }

        Result<bool> openRes;
        if (passphrase) {
            openRes = m_connection.open(path, *passphrase);
            passphrase->clear();
        } else {
            openRes = m_connection.openUnencrypted(path);
        }
        if (!openRes.ok()) {
            emit databaseOpened(false, openRes.error, {});
            return;
        }

        auto checkRes = m_connection.runQuickCheck();
        if (!checkRes.ok()) {
            m_connection.close();
            emit databaseOpened(false, checkRes.error, {});
            return;
        }

        auto schemaRes = m_repo.initializeSchema();
        if (!schemaRes.ok()) {
            m_connection.close();
            emit databaseOpened(false, schemaRes.error, {});
            return;
        }

        // ADR 0004: trashRetentionDays <= 0 disables automatic purge (infinite retention).
        if (trashRetentionDays > 0) {
            const std::int64_t nowUtc = QDateTime::currentSecsSinceEpoch();
            auto purgeRes = m_repo.purgeExpiredTrash(trashRetentionDays, nowUtc);
            if (!purgeRes.ok()) {
                m_connection.close();
                emit databaseOpened(false, purgeRes.error, {});
                return;
            }
        }

        auto nodesRes = m_repo.loadAllActiveNodes();
        if (!nodesRes.ok()) {
            m_connection.close();
            emit databaseOpened(false, nodesRes.error, {});
            return;
        }

        if (seedWelcomeIfEmpty && nodesRes.value->empty()) {
            auto created = m_repo.createNode(std::nullopt, 0, WelcomeContent::title());
            if (!created.ok()) {
                m_connection.close();
                emit databaseOpened(false, created.error, {});
                return;
            }
            auto saved = m_repo.saveNodeContent(*created.value, WelcomeContent::html(),
                                                WelcomeContent::plainText());
            if (!saved.ok()) {
                m_connection.close();
                emit databaseOpened(false, saved.error, {});
                return;
            }
            nodesRes = m_repo.loadAllActiveNodes();
            if (!nodesRes.ok()) {
                m_connection.close();
                emit databaseOpened(false, nodesRes.error, {});
                return;
            }
        }

        // Return cold B-tree pages scanned by PRAGMA quick_check during startup back to the OS.
        m_connection.releaseMemory();
        trimProcessHeap();

        m_dbPath = path;
        emit databaseOpened(true, QString{}, std::move(*nodesRes.value));
    } catch (const std::exception& ex) {
        m_connection.close();
        m_dbPath.clear();
        emit databaseOpened(false, QString::fromUtf8(ex.what()), {});
    } catch (...) {
        m_connection.close();
        m_dbPath.clear();
        emit databaseOpened(false, QStringLiteral("Unknown error while opening database."), {});
    }
}

void DatabaseWorker::closeDatabase(bool createBackup, int maxBackups, const QString& backupDir) {
    try {
        if (!m_connection.isOpen()) {
            m_dbPath.clear();
            return;
        }

        const auto checkRes = m_connection.runQuickCheck();

        if (createBackup && maxBackups > 0 && !backupDir.trimmed().isEmpty()) {
            if (!checkRes.ok()) {
                emit backupCompleted(
                    false, QString{},
                    QStringLiteral("Skipping backup because quick_check failed: ") +
                        checkRes.error);
            } else {
                QString baseName = QFileInfo(m_dbPath).completeBaseName();
                if (baseName.isEmpty()) {
                    baseName = QStringLiteral("database");
                }
                const auto backupRes = BackupService::createAtomicBackup(m_connection, backupDir,
                                                                         baseName, maxBackups);
                if (backupRes.ok()) {
                    emit backupCompleted(true, *backupRes.value, QString{});
                } else {
                    emit backupCompleted(false, QString{}, backupRes.error);
                }
            }
        }

        (void)m_connection.checkpointTruncate();
        m_connection.close();
        m_dbPath.clear();
        trimProcessHeap();
    } catch (const std::exception& ex) {
        m_connection.close();
        m_dbPath.clear();
        trimProcessHeap();
        if (createBackup && maxBackups > 0) {
            emit backupCompleted(false, QString{}, QString::fromUtf8(ex.what()));
        }
    } catch (...) {
        m_connection.close();
        m_dbPath.clear();
        trimProcessHeap();
        if (createBackup && maxBackups > 0) {
            emit backupCompleted(false, QString{},
                                 QStringLiteral("Unknown error while closing database."));
        }
    }
}

void DatabaseWorker::createBackup(const QString& backupDir, const QString& baseName,
                                  int maxBackups) {
    try {
        if (!m_connection.isOpen()) {
            emit backupCompleted(false, QString{}, QStringLiteral("Database is not open."));
            return;
        }

        const auto checkRes = m_connection.runQuickCheck();
        if (!checkRes.ok()) {
            emit backupCompleted(false, QString{},
                                 QStringLiteral("Database quick_check failed before backup: ") +
                                     checkRes.error);
            return;
        }

        QString effectiveBaseName = baseName.trimmed();
        if (effectiveBaseName.isEmpty()) {
            effectiveBaseName = QFileInfo(m_dbPath).completeBaseName();
        }
        if (effectiveBaseName.isEmpty()) {
            effectiveBaseName = QStringLiteral("database");
        }

        const auto backupRes = BackupService::createAtomicBackup(m_connection, backupDir,
                                                                 effectiveBaseName, maxBackups);
        if (!backupRes.ok()) {
            emit backupCompleted(false, QString{}, backupRes.error);
            return;
        }

        emit backupCompleted(true, *backupRes.value, QString{});
    } catch (const std::exception& ex) {
        emit backupCompleted(false, QString{}, QString::fromUtf8(ex.what()));
    } catch (...) {
        emit backupCompleted(false, QString{},
                             QStringLiteral("Unknown error while creating backup."));
    }
}

void DatabaseWorker::exportDatabase(const QString& outputPath) {
    try {
        if (!m_connection.isOpen() || m_dbPath.isEmpty()) {
            emit databaseExported(false, QString{}, QStringLiteral("Database is not open."));
            return;
        }

        const auto cpRes = m_connection.checkpointTruncate();
        if (!cpRes.ok()) {
            emit databaseExported(false, QString{},
                                  QStringLiteral("WAL checkpoint failed before export: ") +
                                      cpRes.error);
            return;
        }

        const auto exportRes = DatabaseExporter::exportDatabase(m_dbPath, outputPath);
        if (!exportRes.ok()) {
            emit databaseExported(false, QString{}, exportRes.error);
            return;
        }

        emit databaseExported(true, outputPath, QString{});
    } catch (const std::exception& ex) {
        emit databaseExported(false, QString{}, QString::fromUtf8(ex.what()));
    } catch (...) {
        emit databaseExported(false, QString{},
                              QStringLiteral("Unknown error while exporting database."));
    }
}

void DatabaseWorker::saveDatabaseAs(const QString& outputPath,
                                    std::shared_ptr<SecureBuffer> targetPassphrase) {
    PassphraseWiper wiper{targetPassphrase};

    try {
        if (!m_connection.isOpen() || m_dbPath.isEmpty()) {
            emit databaseExported(false, QString{}, QStringLiteral("Database is not open."));
            return;
        }

        const auto exportRes = DatabaseExporter::exportDatabaseWithPassphrase(
            m_connection, m_dbPath, outputPath, targetPassphrase.get());
        if (targetPassphrase) {
            targetPassphrase->clear();
        }
        if (!exportRes.ok()) {
            emit databaseExported(false, QString{}, exportRes.error);
            return;
        }

        emit databaseExported(true, outputPath, QString{});
    } catch (const std::exception& ex) {
        emit databaseExported(false, QString{}, QString::fromUtf8(ex.what()));
    } catch (...) {
        emit databaseExported(false, QString{},
                              QStringLiteral("Unknown error while saving database copy."));
    }
}

void DatabaseWorker::rekeyDatabase(std::shared_ptr<SecureBuffer> newPassphrase) {
    PassphraseWiper wiper{newPassphrase};

    auto removeDbSidecars = [](const QString& basePath) {
        QFile::remove(basePath + QStringLiteral("-wal"));
        QFile::remove(basePath + QStringLiteral("-shm"));
    };

    try {
        if (!m_connection.isOpen() || m_dbPath.isEmpty()) {
            emit databaseRekeyed(false, QStringLiteral("Database is not open."));
            return;
        }
        if (!newPassphrase || newPassphrase->view().empty()) {
            emit databaseRekeyed(false, QStringLiteral("New password cannot be empty."));
            return;
        }

        if (m_connection.isEncrypted()) {
            const auto res = m_connection.rekey(*newPassphrase);
            newPassphrase->clear();
            if (!res.ok()) {
                emit databaseRekeyed(false, res.error);
                return;
            }
            emit databaseRekeyed(true, QString{});
            return;
        }

        // Encrypt an unencrypted vault in place using a verified temporary copy.
        // SqliteConnection::open() clears the passphrase buffer it receives, so keep
        // separate RAII copies for export and verification before the final reopen.
        const auto keySpan = newPassphrase->view();
        SecureBuffer exportKey(keySpan.size());
        exportKey.assign(std::string_view(keySpan.data(), keySpan.size()));
        SecureBuffer verifyKey(keySpan.size());
        verifyKey.assign(std::string_view(keySpan.data(), keySpan.size()));

        const QString tempPath = m_dbPath + QStringLiteral(".rekey.tmp");
        const QString backupPath = m_dbPath + QStringLiteral(".rekey.bak");
        QFile::remove(tempPath);
        removeDbSidecars(tempPath);
        QFile::remove(backupPath);
        removeDbSidecars(backupPath);

        const auto exportRes = DatabaseExporter::exportDatabaseWithPassphrase(
            m_connection, m_dbPath, tempPath, &exportKey);
        exportKey.clear();
        if (!exportRes.ok()) {
            verifyKey.clear();
            QFile::remove(tempPath);
            removeDbSidecars(tempPath);
            emit databaseRekeyed(false, exportRes.error);
            return;
        }

        {
            SqliteConnection verifyConn;
            const auto verifyOpen = verifyConn.open(tempPath, verifyKey);
            verifyKey.clear();
            if (!verifyOpen.ok()) {
                QFile::remove(tempPath);
                removeDbSidecars(tempPath);
                emit databaseRekeyed(false,
                                     QStringLiteral("Failed to verify encrypted database: ") +
                                         verifyOpen.error);
                return;
            }
            const auto verifyCheck = verifyConn.runQuickCheck();
            if (!verifyCheck.ok()) {
                verifyConn.close();
                QFile::remove(tempPath);
                removeDbSidecars(tempPath);
                emit databaseRekeyed(false,
                                     QStringLiteral("Encrypted database verification failed: ") +
                                         verifyCheck.error);
                return;
            }
            (void)verifyConn.checkpointTruncate();
            verifyConn.close();
        }
        removeDbSidecars(tempPath);

        auto restoreUnencrypted = [this, &backupPath, &tempPath, &removeDbSidecars]() {
            m_connection.close();
            if (QFileInfo::exists(backupPath)) {
                removeDbSidecars(m_dbPath);
                (void)platform_fs::atomicReplaceFile(backupPath, m_dbPath);
                removeDbSidecars(backupPath);
            }
            QFile::remove(tempPath);
            removeDbSidecars(tempPath);
            (void)m_connection.openUnencrypted(m_dbPath);
        };

        (void)m_connection.checkpointTruncate();
        m_connection.close();

        if (!platform_fs::atomicReplaceFile(m_dbPath, backupPath).ok()) {
            QFile::remove(tempPath);
            removeDbSidecars(tempPath);
            (void)m_connection.openUnencrypted(m_dbPath);
            emit databaseRekeyed(false, QStringLiteral("Failed to prepare vault replacement."));
            return;
        }
        removeDbSidecars(backupPath);

        if (!platform_fs::atomicReplaceFile(tempPath, m_dbPath).ok()) {
            restoreUnencrypted();
            emit databaseRekeyed(false,
                                 QStringLiteral("Failed to replace vault with encrypted copy."));
            return;
        }
        removeDbSidecars(m_dbPath);

        const auto reopenRes = m_connection.open(m_dbPath, *newPassphrase);
        newPassphrase->clear();
        if (!reopenRes.ok()) {
            restoreUnencrypted();
            emit databaseRekeyed(false, QStringLiteral("Failed to reopen encrypted vault: ") +
                                            reopenRes.error);
            return;
        }

        const auto finalCheck = m_connection.runQuickCheck();
        if (!finalCheck.ok()) {
            restoreUnencrypted();
            emit databaseRekeyed(false, QStringLiteral("Encrypted vault quick_check failed: ") +
                                            finalCheck.error);
            return;
        }

        QFile::remove(backupPath);
        removeDbSidecars(backupPath);
        emit databaseRekeyed(true, QString{});
    } catch (const std::exception& ex) {
        emit databaseRekeyed(false, QString::fromUtf8(ex.what()));
    } catch (...) {
        emit databaseRekeyed(false, QStringLiteral("Unknown error while updating password."));
    }
}

void DatabaseWorker::fetchNodeContent(NodeId id) {
    try {
        if (!m_connection.isOpen()) {
            emit nodeContentLoaded(id, NodeContent{id, {}, {}},
                                   QStringLiteral("Database is not open."));
            return;
        }

        auto res = m_repo.loadNodeContent(id);
        if (!res.ok()) {
            emit nodeContentLoaded(id, NodeContent{id, {}, {}}, res.error);
            return;
        }

        emit nodeContentLoaded(id, *res.value, QString{});
    } catch (const std::exception& ex) {
        emit nodeContentLoaded(id, NodeContent{id, {}, {}}, QString::fromUtf8(ex.what()));
    } catch (...) {
        emit nodeContentLoaded(id, NodeContent{id, {}, {}},
                               QStringLiteral("Unknown error while loading node content."));
    }
}

void DatabaseWorker::saveNodeContent(NodeId id, const QString& html, const QString& plainText,
                                     const std::vector<ImageId>& imageIds) {
    try {
        if (!m_connection.isOpen()) {
            emit nodeSaved(id, false, QStringLiteral("Database is not open."));
            return;
        }

        auto saveRes = m_repo.saveNodeContent(id, html, plainText);
        if (!saveRes.ok()) {
            emit nodeSaved(id, false, saveRes.error);
            return;
        }

        // Do not prune existing node_image_refs or delete orphan BLOBs when the HTML snapshot
        // still contains unresolved db://img/pending_<token> placeholders whose storeImageAsync
        // calls may already have committed on this worker thread.
        const bool pruneUnreferenced = !html.contains(QLatin1StringView("db://img/pending_"));
        auto refRes = m_repo.syncNodeImageRefs(id, imageIds, pruneUnreferenced);
        if (!refRes.ok()) {
            emit nodeSaved(id, false, refRes.error);
            return;
        }

        emit nodeSaved(id, true, QString{});
    } catch (const std::exception& ex) {
        emit nodeSaved(id, false, QString::fromUtf8(ex.what()));
    } catch (...) {
        emit nodeSaved(id, false, QStringLiteral("Unknown error while saving node content."));
    }
}

void DatabaseWorker::storeImageAsync(NodeId nodeId, int tempToken, const EncodedImage& img,
                                     bool dedup) {
    try {
        if (!m_connection.isOpen()) {
            emit imageStored(nodeId, tempToken, 0, QStringLiteral("Database is not open."));
            return;
        }

        auto res = m_repo.storeImage(nodeId, img, dedup);
        if (!res.ok()) {
            emit imageStored(nodeId, tempToken, 0, res.error);
            return;
        }

        emit imageStored(nodeId, tempToken, *res.value, QString{});
    } catch (const std::exception& ex) {
        emit imageStored(nodeId, tempToken, 0, QString::fromUtf8(ex.what()));
    } catch (...) {
        emit imageStored(nodeId, tempToken, 0,
                         QStringLiteral("Unknown error while storing image."));
    }
}

void DatabaseWorker::fetchImageBlob(ImageId imageId) {
    try {
        if (!m_connection.isOpen()) {
            emit imageBlobLoaded(imageId, QByteArray{});
            return;
        }

        auto res = m_repo.loadImageBlob(imageId);
        if (!res.ok()) {
            emit imageBlobLoaded(imageId, QByteArray{});
            return;
        }

        emit imageBlobLoaded(imageId, *res.value);
    } catch (...) {
        emit imageBlobLoaded(imageId, QByteArray{});
    }
}

void DatabaseWorker::searchGlobal(const QString& query) {
    try {
        if (!m_connection.isOpen()) {
            emit searchResultsReady({});
            return;
        }

        auto res = m_repo.searchFts(query);
        if (!res.ok()) {
            emit searchResultsReady({});
            return;
        }

        emit searchResultsReady(*res.value);
    } catch (...) {
        emit searchResultsReady({});
    }
}

void DatabaseWorker::createNode(std::optional<NodeId> parentId, int sortOrder,
                                const QString& title) {
    const QString op = QStringLiteral("createNode");
    try {
        if (!ensureOpen(op)) {
            return;
        }

        auto res = m_repo.createNode(parentId, sortOrder, title);
        if (!res.ok()) {
            emit operationFailed(op, res.error);
            return;
        }

        emitActiveNodes(op, *res.value);
    } catch (const std::exception& ex) {
        emit operationFailed(op, QString::fromUtf8(ex.what()));
    } catch (...) {
        emit operationFailed(op, QStringLiteral("Unknown error while creating node."));
    }
}

void DatabaseWorker::renameNode(NodeId id, const QString& newTitle) {
    const QString op = QStringLiteral("renameNode");
    try {
        if (!ensureOpen(op)) {
            return;
        }

        auto res = m_repo.renameNode(id, newTitle);
        if (!res.ok()) {
            emit operationFailed(op, res.error);
            return;
        }

        emitActiveNodes(op, std::nullopt);
    } catch (const std::exception& ex) {
        emit operationFailed(op, QString::fromUtf8(ex.what()));
    } catch (...) {
        emit operationFailed(op, QStringLiteral("Unknown error while renaming node."));
    }
}

void DatabaseWorker::moveNode(NodeId id, std::optional<NodeId> newParentId, int newOrder) {
    const QString op = QStringLiteral("moveNode");
    try {
        if (!ensureOpen(op)) {
            return;
        }

        auto res = m_repo.reparentAndReorderNode(id, newParentId, newOrder);
        if (!res.ok()) {
            emit operationFailed(op, res.error);
            return;
        }

        emitActiveNodes(op, std::nullopt);
    } catch (const std::exception& ex) {
        emit operationFailed(op, QString::fromUtf8(ex.what()));
    } catch (...) {
        emit operationFailed(op, QStringLiteral("Unknown error while moving node."));
    }
}

void DatabaseWorker::duplicateNode(NodeId id) {
    const QString op = QStringLiteral("duplicateNode");
    try {
        if (!ensureOpen(op)) {
            return;
        }

        auto res = m_repo.duplicateSubtree(id);
        if (!res.ok()) {
            emit operationFailed(op, res.error);
            return;
        }

        emitActiveNodes(op, *res.value);
    } catch (const std::exception& ex) {
        emit operationFailed(op, QString::fromUtf8(ex.what()));
    } catch (...) {
        emit operationFailed(op, QStringLiteral("Unknown error while duplicating node."));
    }
}

void DatabaseWorker::copyNodeToParent(NodeId sourceId, std::optional<NodeId> targetParentId,
                                      int targetOrder) {
    const QString op = QStringLiteral("copyNodeToParent");
    try {
        if (!ensureOpen(op)) {
            return;
        }

        auto res = m_repo.copySubtree(sourceId, targetParentId, targetOrder);
        if (!res.ok()) {
            emit operationFailed(op, res.error);
            return;
        }

        emitActiveNodes(op, *res.value);
    } catch (const std::exception& ex) {
        emit operationFailed(op, QString::fromUtf8(ex.what()));
    } catch (...) {
        emit operationFailed(op, QStringLiteral("Unknown error while pasting copied node."));
    }
}

void DatabaseWorker::moveToTrash(NodeId id) {
    const QString op = QStringLiteral("moveToTrash");
    try {
        if (!ensureOpen(op)) {
            return;
        }

        const std::int64_t nowUtc = QDateTime::currentSecsSinceEpoch();
        auto res = m_repo.moveToTrash(id, nowUtc);
        if (!res.ok()) {
            emit operationFailed(op, res.error);
            return;
        }

        emitActiveNodes(op, std::nullopt);
        emitTrashNodes(op);
    } catch (const std::exception& ex) {
        emit operationFailed(op, QString::fromUtf8(ex.what()));
    } catch (...) {
        emit operationFailed(op, QStringLiteral("Unknown error while moving node to trash."));
    }
}

void DatabaseWorker::fetchTrashNodes() {
    const QString op = QStringLiteral("fetchTrashNodes");
    try {
        if (!ensureOpen(op)) {
            return;
        }

        emitTrashNodes(op);
    } catch (const std::exception& ex) {
        emit operationFailed(op, QString::fromUtf8(ex.what()));
    } catch (...) {
        emit operationFailed(op, QStringLiteral("Unknown error while loading trash nodes."));
    }
}

void DatabaseWorker::restoreFromTrash(NodeId id) {
    const QString op = QStringLiteral("restoreFromTrash");
    try {
        if (!ensureOpen(op)) {
            return;
        }

        auto res = m_repo.restoreFromTrash(id);
        if (!res.ok()) {
            emit operationFailed(op, res.error);
            return;
        }

        emitActiveNodes(op, id);
        emitTrashNodes(op);
    } catch (const std::exception& ex) {
        emit operationFailed(op, QString::fromUtf8(ex.what()));
    } catch (...) {
        emit operationFailed(op, QStringLiteral("Unknown error while restoring node from trash."));
    }
}

void DatabaseWorker::deletePermanently(NodeId id) {
    const QString op = QStringLiteral("deletePermanently");
    try {
        if (!ensureOpen(op)) {
            return;
        }

        auto res = m_repo.deletePermanently(id);
        if (!res.ok()) {
            emit operationFailed(op, res.error);
            return;
        }

        emitActiveNodes(op, std::nullopt);
        emitTrashNodes(op);
    } catch (const std::exception& ex) {
        emit operationFailed(op, QString::fromUtf8(ex.what()));
    } catch (...) {
        emit operationFailed(op, QStringLiteral("Unknown error while deleting node permanently."));
    }
}

void DatabaseWorker::emptyTrash() {
    const QString op = QStringLiteral("emptyTrash");
    try {
        if (!ensureOpen(op)) {
            return;
        }

        auto trashRes = m_repo.loadTrashNodes();
        if (!trashRes.ok()) {
            emit operationFailed(op, trashRes.error);
            return;
        }

        std::unordered_set<NodeId> trashedIds;
        trashedIds.reserve(trashRes.value->size());
        for (const auto& node : *trashRes.value) {
            trashedIds.insert(node.id);
        }

        // Delete only top-level trashed roots; ON DELETE CASCADE removes descendants.
        for (const auto& node : *trashRes.value) {
            const bool isTopLevel =
                !node.parentId.has_value() || !trashedIds.contains(*node.parentId);
            if (!isTopLevel) {
                continue;
            }
            auto delRes = m_repo.deletePermanently(node.id);
            if (!delRes.ok()) {
                emit operationFailed(op, delRes.error);
                emitTrashNodes(op);
                return;
            }
        }

        emitTrashNodes(op);
    } catch (const std::exception& ex) {
        emit operationFailed(op, QString::fromUtf8(ex.what()));
    } catch (...) {
        emit operationFailed(op, QStringLiteral("Unknown error while emptying trash."));
    }
}

bool DatabaseWorker::ensureOpen(const QString& operation) {
    if (!m_connection.isOpen()) {
        emit operationFailed(operation, QStringLiteral("Database is not open."));
        return false;
    }
    return true;
}

void DatabaseWorker::emitActiveNodes(const QString& operation, std::optional<NodeId> focusNodeId) {
    auto activeRes = m_repo.loadAllActiveNodes();
    if (!activeRes.ok()) {
        emit operationFailed(operation, activeRes.error);
        return;
    }
    emit treeNodesUpdated(std::move(*activeRes.value), focusNodeId);
}

void DatabaseWorker::emitTrashNodes(const QString& operation) {
    auto trashRes = m_repo.loadTrashNodes();
    if (!trashRes.ok()) {
        emit operationFailed(operation, trashRes.error);
        return;
    }
    emit trashNodesLoaded(std::move(*trashRes.value));
}

void DatabaseWorker::releaseMemory() {
    try {
        if (m_connection.isOpen()) {
            m_connection.releaseMemory();
            trimProcessHeap();
        }
    } catch (...) {
        // Ignore exceptions during best-effort memory release.
    }
}

} // namespace ste
