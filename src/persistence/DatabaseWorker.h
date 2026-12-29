#pragma once

#include "persistence/DatabaseRepository.h"
#include "persistence/SqliteConnection.h"
#include "utils/Types.h"

#include <QByteArray>
#include <QObject>
#include <QString>

#include <memory>
#include <vector>

namespace ste {

class SecureBuffer;

// QObject moved to a dedicated QThread (async interface for the UI).
class DatabaseWorker : public QObject {
    Q_OBJECT

public:
    explicit DatabaseWorker(QObject* parent = nullptr);
    ~DatabaseWorker() override;

public slots:
    void openDatabase(const QString& path, std::shared_ptr<SecureBuffer> passphrase,
                      int trashRetentionDays);
    void closeDatabase(bool createBackup, int maxBackups, const QString& backupDir);
    void fetchNodeContent(NodeId id);
    void saveNodeContent(NodeId id, const QString& html, const QString& plainText,
                         const std::vector<ImageId>& imageIds);
    void storeImageAsync(NodeId nodeId, int tempToken, const EncodedImage& img, bool dedup);
    void fetchImageBlob(ImageId imageId);
    void searchGlobal(const QString& query);
    void releaseMemory();

signals:
    void databaseOpened(bool ok, const QString& error, std::vector<NodeMeta> activeNodes);
    void nodeContentLoaded(NodeId id, const NodeContent& content, const QString& error);
    void nodeSaved(NodeId id, bool ok, const QString& error);
    void imageStored(NodeId nodeId, int tempToken, ImageId finalId, const QString& error);
    void imageBlobLoaded(ImageId imageId, const QByteArray& webpBlob);
    void searchResultsReady(const std::vector<SearchHit>& hits);

private:
    static void registerMetaTypes();

    SqliteConnection m_connection;
    DatabaseRepository m_repo;
};

} // namespace ste
