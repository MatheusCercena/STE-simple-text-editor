#pragma once

#include "services/NoteCache.h"
#include "utils/Types.h"

#include <QByteArray>
#include <QDateTime>
#include <QImage>
#include <QObject>
#include <QSize>
#include <QString>
#include <QThreadPool>
#include <QTimer>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ste {

class DatabaseWorker;

struct DocumentSnapshot {
    QString html;
    QString plainText;
    std::vector<ImageId> imageIds;
};

// Coordinates active note caching, dirty tracking, periodic auto-save (FR-07),
// and light hibernation on window minimize/restore (NFR-17) on the UI thread.
class SessionController : public QObject {
    Q_OBJECT

public:
    enum class SaveState {
        Clean,
        Dirty,
        Saving,
        Saved,
        Error,
    };
    Q_ENUM(SaveState)

    using SnapshotProvider = std::function<DocumentSnapshot()>;

    static constexpr int kDefaultAutoSaveIntervalMs = 60'000;

    explicit SessionController(DatabaseWorker* worker = nullptr, QObject* parent = nullptr,
                               int autoSaveIntervalMs = kDefaultAutoSaveIntervalMs);
    ~SessionController() override;

    void setSnapshotProvider(SnapshotProvider provider);
    void setAutoSaveIntervalMs(int intervalMs);
    void setImageDeduplicationEnabled(bool enabled) noexcept;
    [[nodiscard]] bool imageDeduplicationEnabled() const noexcept;

    void startSession();
    void selectNode(NodeId id);
    void markDirty();
    bool flushNow();
    void invalidateNode(NodeId id);
    void submitPendingImage(int tempToken, const QImage& image);
    void requestImageLoad(ImageId imageId);
    void requestImageLoadScaled(ImageId imageId, const QSize& targetSize);
    [[nodiscard]] bool hasInFlightImagesForNode(NodeId nodeId) const noexcept;
    void handleMinimized();
    void handleRestored();
    void clearSession();
    [[nodiscard]] QThreadPool* imageWorkPool() noexcept;

    [[nodiscard]] std::optional<NodeId> activeNodeId() const noexcept;
    [[nodiscard]] bool isDirty() const noexcept;
    [[nodiscard]] bool isSaveInFlight() const noexcept;
    [[nodiscard]] bool isMinimized() const noexcept;
    [[nodiscard]] bool isAutoSaveTimerActive() const noexcept;
    [[nodiscard]] int autoSaveIntervalMs() const noexcept;
    [[nodiscard]] SaveState saveState() const noexcept;
    [[nodiscard]] QDateTime lastSavedAt() const noexcept;
    [[nodiscard]] QString lastError() const;
    [[nodiscard]] const NoteCache& cache() const noexcept;

signals:
    void statusChanged(ste::SessionController::SaveState state, const QDateTime& timestamp,
                       const QString& errorMessage);
    void noteContentReady(ste::NodeId id, const ste::NodeContent& content);
    void noteLoadFailed(ste::NodeId id, const QString& error);
    void saveFailed(ste::NodeId id, const QString& error);
    void nodeSaveCompleted(ste::NodeId id, bool ok, const QString& error);
    void imageReady(ste::NodeId nodeId, int tempToken, ste::ImageId finalId, int width, int height);
    void imageInsertFailed(ste::NodeId nodeId, int tempToken, const QString& error);
    void imageDecoded(ste::ImageId imageId, const QImage& image);
    void imageLoadFailed(ste::ImageId imageId, const QString& error);
    void imageLoadsReset();

    // Outbound async requests connected to DatabaseWorker slots (Qt::AutoConnection).
    void requestFetchNodeContent(ste::NodeId id);
    void requestSaveNodeContent(ste::NodeId id, const QString& html, const QString& plainText,
                                const std::vector<ste::ImageId>& imageIds);
    void requestStoreImage(ste::NodeId nodeId, int tempToken, const ste::EncodedImage& img,
                           bool dedup);
    void requestFetchImageBlob(ste::ImageId imageId);
    void requestReleaseMemory();

public slots:
    void onNodeContentLoaded(ste::NodeId id, const ste::NodeContent& content, const QString& error);
    void onNodeSaved(ste::NodeId id, bool ok, const QString& error);
    void onImageStored(ste::NodeId nodeId, int tempToken, ste::ImageId finalId,
                       const QString& error);
    void onImageBlobLoaded(ste::ImageId imageId, const QByteArray& webpBlob);

private slots:
    void onAutoSaveTimeout();

private:
    void setSaveState(SaveState state, const QDateTime& timestamp = QDateTime{},
                      const QString& errorMessage = QString{});
    void resolveBackgroundNodeToken(NodeId nodeId, int tempToken, ImageId finalId);
    void flushBackgroundNodeIfSettled(NodeId nodeId);

    DatabaseWorker* m_worker = nullptr;
    NoteCache m_cache;
    QTimer m_autoSaveTimer;
    QThreadPool m_imageWorkPool;
    SnapshotProvider m_snapshotProvider;

    struct InFlightImageJob {
        qint64 imageCacheKey = 0;
        QSize encodedSize;
        std::vector<int> coalescedTokens;
    };
    std::map<std::pair<NodeId, int>, InFlightImageJob> m_inFlightImages;
    std::map<std::pair<NodeId, qint64>, int> m_inFlightByCacheKey;
    std::unordered_map<NodeId, NodeContent> m_pendingBackgroundNodes;
    std::unordered_map<ImageId, QSize> m_inFlightImageLoads;
    std::uint64_t m_imageLoadGeneration = 0;

    std::optional<NodeId> m_activeNodeId;
    std::optional<NodeId> m_pendingFetchNodeId;
    std::optional<NodeId> m_savingNodeId;
    NodeContent m_pendingSavedContent;

    bool m_sessionActive = false;
    bool m_isDirty = false;
    bool m_saveInFlight = false;
    bool m_isMinimized = false;
    bool m_imageDeduplicationEnabled = true;

    std::uint64_t m_editRevision = 0;
    std::uint64_t m_savingRevision = 0;

    SaveState m_saveState = SaveState::Clean;
    QDateTime m_lastSavedAt;
    QString m_lastError;
};

} // namespace ste
