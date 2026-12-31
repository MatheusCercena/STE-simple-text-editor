#pragma once

#include "persistence/DatabaseRepository.h"
#include "persistence/SqliteConnection.h"
#include "utils/Types.h"

#include <QByteArray>
#include <QObject>
#include <QString>

#include <memory>
#include <optional>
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
                      int trashRetentionDays, bool seedWelcomeIfEmpty = false);
    void closeDatabase(bool createBackup, int maxBackups, const QString& backupDir);
    void createBackup(const QString& backupDir, const QString& baseName, int maxBackups);
    void exportDatabase(const QString& outputPath);
    void saveDatabaseAs(const QString& outputPath, std::shared_ptr<SecureBuffer> targetPassphrase);
    void rekeyDatabase(std::shared_ptr<SecureBuffer> newPassphrase);
    void fetchNodeContent(NodeId id);
    void saveNodeContent(NodeId id, const QString& html, const QString& plainText,
                         const std::vector<ImageId>& imageIds);
    void storeImageAsync(NodeId nodeId, int tempToken, const EncodedImage& img, bool dedup);
    void fetchImageBlob(ImageId imageId);
    void searchGlobal(const QString& query);
    void createNode(std::optional<NodeId> parentId, int sortOrder, const QString& title);
    void renameNode(NodeId id, const QString& newTitle);
    void moveNode(NodeId id, std::optional<NodeId> newParentId, int newOrder);
    void duplicateNode(NodeId id);
    void copyNodeToParent(NodeId sourceId, std::optional<NodeId> targetParentId, int targetOrder);
    void moveToTrash(NodeId id);
    void fetchTrashNodes();
    void restoreFromTrash(NodeId id);
    void deletePermanently(NodeId id);
    void emptyTrash();
    void releaseMemory();

signals:
    void databaseOpened(bool ok, const QString& error, std::vector<NodeMeta> activeNodes);
    void nodeContentLoaded(NodeId id, const NodeContent& content, const QString& error);
    void nodeSaved(NodeId id, bool ok, const QString& error);
    void imageStored(NodeId nodeId, int tempToken, ImageId finalId, const QString& error);
    void imageBlobLoaded(ImageId imageId, const QByteArray& webpBlob);
    void searchResultsReady(const std::vector<SearchHit>& hits);
    void treeNodesUpdated(std::vector<NodeMeta> activeNodes, std::optional<NodeId> focusNodeId);
    void trashNodesLoaded(std::vector<NodeMeta> trashNodes);
    void backupCompleted(bool ok, const QString& backupPath, const QString& error);
    void databaseExported(bool ok, const QString& outputPath, const QString& error);
    void databaseRekeyed(bool ok, const QString& error);
    void operationFailed(const QString& operation, const QString& error);

private:
    static void registerMetaTypes();
    bool ensureOpen(const QString& operation);
    void emitActiveNodes(const QString& operation, std::optional<NodeId> focusNodeId);
    void emitTrashNodes(const QString& operation);

    SqliteConnection m_connection;
    DatabaseRepository m_repo;
    QString m_dbPath;
};

} // namespace ste
