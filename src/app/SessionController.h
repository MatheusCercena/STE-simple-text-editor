#pragma once

#include "services/NoteCache.h"
#include "utils/Types.h"

#include <QDateTime>
#include <QObject>
#include <QString>
#include <QTimer>

#include <cstdint>
#include <functional>
#include <optional>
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

    void setSnapshotProvider(SnapshotProvider provider);
    void setAutoSaveIntervalMs(int intervalMs);

    void startSession();
    void selectNode(NodeId id);
    void markDirty();
    bool flushNow();
    void invalidateNode(NodeId id);
    void handleMinimized();
    void handleRestored();
    void clearSession();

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

    // Outbound async requests connected to DatabaseWorker slots (Qt::AutoConnection).
    void requestFetchNodeContent(ste::NodeId id);
    void requestSaveNodeContent(ste::NodeId id, const QString& html, const QString& plainText,
                                const std::vector<ste::ImageId>& imageIds);
    void requestReleaseMemory();

public slots:
    void onNodeContentLoaded(ste::NodeId id, const ste::NodeContent& content, const QString& error);
    void onNodeSaved(ste::NodeId id, bool ok, const QString& error);

private slots:
    void onAutoSaveTimeout();

private:
    void setSaveState(SaveState state, const QDateTime& timestamp = QDateTime{},
                      const QString& errorMessage = QString{});

    DatabaseWorker* m_worker = nullptr;
    NoteCache m_cache;
    QTimer m_autoSaveTimer;
    SnapshotProvider m_snapshotProvider;

    std::optional<NodeId> m_activeNodeId;
    std::optional<NodeId> m_pendingFetchNodeId;
    std::optional<NodeId> m_savingNodeId;
    NodeContent m_pendingSavedContent;

    bool m_sessionActive = false;
    bool m_isDirty = false;
    bool m_saveInFlight = false;
    bool m_isMinimized = false;

    std::uint64_t m_editRevision = 0;
    std::uint64_t m_savingRevision = 0;

    SaveState m_saveState = SaveState::Clean;
    QDateTime m_lastSavedAt;
    QString m_lastError;
};

} // namespace ste
