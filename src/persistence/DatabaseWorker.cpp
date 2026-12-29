#include "persistence/DatabaseWorker.h"

#include "utils/SecureBuffer.h"

#include <QDateTime>
#include <QMetaType>

#include <exception>
#include <mutex>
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
                                  int trashRetentionDays) {
    PassphraseWiper wiper{passphrase};

    try {
        if (!passphrase) {
            emit databaseOpened(false, QStringLiteral("Passphrase buffer is null."), {});
            return;
        }

        if (m_connection.isOpen()) {
            m_connection.close();
        }

        auto openRes = m_connection.open(path, *passphrase);
        passphrase->clear();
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

        emit databaseOpened(true, QString{}, std::move(*nodesRes.value));
    } catch (const std::exception& ex) {
        m_connection.close();
        emit databaseOpened(false, QString::fromUtf8(ex.what()), {});
    } catch (...) {
        m_connection.close();
        emit databaseOpened(false, QStringLiteral("Unknown error while opening database."), {});
    }
}

void DatabaseWorker::closeDatabase(bool createBackup, int maxBackups, const QString& backupDir) {
    try {
        if (!m_connection.isOpen()) {
            return;
        }

        (void)m_connection.runQuickCheck();

        // TODO(M4.3): Integrate BackupService::createAtomicBackup() here when createBackup
        // is true and maxBackups > 0 using backupDir.
        (void)createBackup;
        (void)maxBackups;
        (void)backupDir;

        (void)m_connection.checkpointTruncate();
        m_connection.close();
    } catch (...) {
        m_connection.close();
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

        auto refRes = m_repo.syncNodeImageRefs(id, imageIds);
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

void DatabaseWorker::releaseMemory() {
    try {
        if (m_connection.isOpen()) {
            m_connection.releaseMemory();
        }
    } catch (...) {
        // Ignore exceptions during best-effort memory release.
    }
}

} // namespace ste
