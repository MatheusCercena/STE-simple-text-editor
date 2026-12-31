#include "app/SessionController.h"

#include "persistence/DatabaseWorker.h"
#include "services/ImagePipeline.h"
#include "utils/MemoryTuning.h"

#include <QMetaObject>
#include <QMetaType>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QThread>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <utility>

namespace ste {

namespace {

std::vector<ImageId> extractResolvedImageIds(const QString& html) {
    std::vector<ImageId> ids;
    if (html.isEmpty()) {
        return ids;
    }

    static const QRegularExpression kImgSrcRegex(
        QStringLiteral(R"re(<img\b[^>]*\bsrc\s*=\s*(?:"([^"]*)"|'([^']*)'))re"),
        QRegularExpression::CaseInsensitiveOption);

    QSet<ImageId> seen;
    QRegularExpressionMatchIterator it = kImgSrcRegex.globalMatch(html);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        const QString rawUrl = !match.captured(1).isEmpty() ? match.captured(1) : match.captured(2);
        const QUrl url(rawUrl.trimmed());
        if (!url.isValid() ||
            url.scheme().compare(QLatin1StringView("db"), Qt::CaseInsensitive) != 0 ||
            url.host().compare(QLatin1StringView("img"), Qt::CaseInsensitive) != 0 ||
            !url.query().isEmpty() || !url.fragment().isEmpty() || url.port() != -1 ||
            !url.userInfo().isEmpty()) {
            continue;
        }
        QString path = url.path();
        if (!path.startsWith(QLatin1Char('/'))) {
            continue;
        }
        path.remove(0, 1);
        if (path.isEmpty()) {
            continue;
        }
        bool allDigits = true;
        for (const QChar ch : path) {
            if (!ch.isDigit()) {
                allDigits = false;
                break;
            }
        }
        if (!allDigits) {
            continue;
        }
        bool ok = false;
        const ImageId id = path.toLongLong(&ok);
        if (ok && id > 0 && !seen.contains(id)) {
            seen.insert(id);
            ids.push_back(id);
        }
    }
    return ids;
}

void replacePendingTokenInHtml(QString& html, int tempToken, ImageId finalId) {
    const QString finalDouble = QStringLiteral("\"db://img/%1\"").arg(finalId);
    const QString finalSingle = QStringLiteral("'db://img/%1'").arg(finalId);
    html.replace(QStringLiteral("\"db://img/pending_%1\"").arg(tempToken), finalDouble);
    html.replace(QStringLiteral("'db://img/pending_%1'").arg(tempToken), finalSingle);
}

} // namespace

SessionController::SessionController(DatabaseWorker* worker, QObject* parent,
                                     int autoSaveIntervalMs)
    : QObject(parent), m_worker(worker), m_autoSaveTimer(this) {
    qRegisterMetaType<NodeId>("ste::NodeId");
    qRegisterMetaType<ImageId>("ste::ImageId");
    qRegisterMetaType<NodeContent>("ste::NodeContent");
    qRegisterMetaType<EncodedImage>("ste::EncodedImage");
    qRegisterMetaType<std::vector<ImageId>>("std::vector<ste::ImageId>");
    qRegisterMetaType<SaveState>("ste::SessionController::SaveState");

    // Use a single serialized background pool (1 thread, 10s idle expiry, 1 MiB stack outside ASan)
    // for all WebP encode/decode tasks so encode and decode buffers never overlap in RAM and the
    // thread exits cleanly during text-only editing (NFR-11, NFR-12).
    m_imageWorkPool.setMaxThreadCount(1);
    m_imageWorkPool.setExpiryTimeout(10'000);
    if constexpr (!isAddressSanitizerBuild()) {
        m_imageWorkPool.setStackSize(1024U * 1024U);
    }

    m_autoSaveTimer.setSingleShot(false);
    m_autoSaveTimer.setInterval(autoSaveIntervalMs > 0 ? autoSaveIntervalMs
                                                       : kDefaultAutoSaveIntervalMs);
    connect(&m_autoSaveTimer, &QTimer::timeout, this, &SessionController::onAutoSaveTimeout);

    if (m_worker != nullptr) {
        connect(this, &SessionController::requestFetchNodeContent, m_worker,
                &DatabaseWorker::fetchNodeContent);
        connect(this, &SessionController::requestSaveNodeContent, m_worker,
                &DatabaseWorker::saveNodeContent);
        connect(this, &SessionController::requestStoreImage, m_worker,
                &DatabaseWorker::storeImageAsync);
        connect(this, &SessionController::requestFetchImageBlob, m_worker,
                &DatabaseWorker::fetchImageBlob);
        connect(this, &SessionController::requestReleaseMemory, m_worker,
                &DatabaseWorker::releaseMemory);
        connect(m_worker, &DatabaseWorker::nodeContentLoaded, this,
                &SessionController::onNodeContentLoaded);
        connect(m_worker, &DatabaseWorker::nodeSaved, this, &SessionController::onNodeSaved);
        connect(m_worker, &DatabaseWorker::imageStored, this, &SessionController::onImageStored);
        connect(m_worker, &DatabaseWorker::imageBlobLoaded, this,
                &SessionController::onImageBlobLoaded);
    }
}

SessionController::~SessionController() {
    m_imageWorkPool.waitForDone();
}

QThreadPool* SessionController::imageWorkPool() noexcept {
    return &m_imageWorkPool;
}

void SessionController::setSnapshotProvider(SnapshotProvider provider) {
    m_snapshotProvider = std::move(provider);
}

void SessionController::setAutoSaveIntervalMs(int intervalMs) {
    if (intervalMs <= 0) {
        return;
    }
    m_autoSaveTimer.setInterval(intervalMs);
}

void SessionController::setImageDeduplicationEnabled(bool enabled) noexcept {
    m_imageDeduplicationEnabled = enabled;
}

bool SessionController::imageDeduplicationEnabled() const noexcept {
    return m_imageDeduplicationEnabled;
}

void SessionController::startSession() {
    m_sessionActive = true;
    if (!m_isMinimized && !m_autoSaveTimer.isActive()) {
        m_autoSaveTimer.start();
    }
}

void SessionController::selectNode(NodeId id) {
    if (m_activeNodeId.has_value() && *m_activeNodeId == id && !m_pendingFetchNodeId.has_value()) {
        return;
    }

    bool flushedPrevious = false;
    if (m_activeNodeId.has_value()) {
        const NodeId prevId = *m_activeNodeId;
        if (m_isDirty) {
            flushedPrevious = flushNow();
        } else if (m_snapshotProvider && hasInFlightImagesForNode(prevId)) {
            const DocumentSnapshot snap = m_snapshotProvider();
            m_pendingBackgroundNodes[prevId] = NodeContent{prevId, snap.html, snap.plainText};
        }
    }

    m_sessionActive = true;
    if (!m_isMinimized && !m_autoSaveTimer.isActive()) {
        m_autoSaveTimer.start();
    }

    m_activeNodeId = id;
    m_isDirty = false;
    ++m_editRevision;
    ++m_imageLoadGeneration;
    m_inFlightImageLoads.clear();
    emit imageLoadsReset();
    m_pendingFetchNodeId.reset();
    if (!flushedPrevious) {
        if (m_lastSavedAt.isValid()) {
            setSaveState(SaveState::Saved, m_lastSavedAt);
        } else {
            setSaveState(SaveState::Clean);
        }
    }

    if (auto bgIt = m_pendingBackgroundNodes.find(id); bgIt != m_pendingBackgroundNodes.end()) {
        NodeContent latest = bgIt->second;
        if (!hasInFlightImagesForNode(id)) {
            m_pendingBackgroundNodes.erase(bgIt);
        }
        m_cache.put(latest);
        emit noteContentReady(id, latest);
        return;
    }

    if (auto cached = m_cache.get(id); cached.has_value()) {
        emit noteContentReady(id, *cached);
        return;
    }

    m_pendingFetchNodeId = id;
    emit requestFetchNodeContent(id);
}

void SessionController::markDirty() {
    if (!m_activeNodeId.has_value()) {
        return;
    }

    m_isDirty = true;
    ++m_editRevision;
    m_cache.invalidate(*m_activeNodeId);
    setSaveState(SaveState::Dirty, m_lastSavedAt);
}

bool SessionController::flushNow() {
    if (!m_activeNodeId.has_value() || !m_isDirty || m_saveInFlight || !m_snapshotProvider) {
        return false;
    }

    const NodeId nodeId = *m_activeNodeId;
    DocumentSnapshot snapshot = m_snapshotProvider();

    if (hasInFlightImagesForNode(nodeId) ||
        snapshot.html.contains(QLatin1StringView("db://img/pending_"))) {
        m_pendingBackgroundNodes[nodeId] = NodeContent{nodeId, snapshot.html, snapshot.plainText};
    } else {
        m_pendingBackgroundNodes.erase(nodeId);
    }

    m_saveInFlight = true;
    m_savingNodeId = nodeId;
    m_savingRevision = m_editRevision;
    m_pendingSavedContent = NodeContent{nodeId, snapshot.html, snapshot.plainText};

    m_cache.invalidate(nodeId);
    setSaveState(SaveState::Saving, m_lastSavedAt);

    emit requestSaveNodeContent(nodeId, snapshot.html, snapshot.plainText, snapshot.imageIds);
    return true;
}

void SessionController::invalidateNode(NodeId id) {
    m_cache.invalidate(id);
    m_pendingBackgroundNodes.erase(id);

    if (m_savingNodeId.has_value() && *m_savingNodeId == id) {
        m_saveInFlight = false;
        m_savingNodeId.reset();
        m_pendingSavedContent = NodeContent{};
    }

    if (m_activeNodeId.has_value() && *m_activeNodeId == id) {
        m_activeNodeId.reset();
        m_pendingFetchNodeId.reset();
        m_isDirty = false;
        ++m_editRevision;
        setSaveState(SaveState::Clean);
    }
}

void SessionController::submitPendingImage(int tempToken, const QImage& image) {
    if (tempToken <= 0 || image.isNull()) {
        emit imageInsertFailed(m_activeNodeId.value_or(0), tempToken,
                               QStringLiteral("Invalid image for insertion"));
        return;
    }
    if (!m_activeNodeId.has_value()) {
        emit imageInsertFailed(0, tempToken, QStringLiteral("No active node selected"));
        return;
    }

    const NodeId nodeId = *m_activeNodeId;
    const bool dedup = m_imageDeduplicationEnabled;
    const qint64 cacheKey = image.cacheKey();

    // Coalesce identical in-flight image submissions (e.g., rapid Ctrl+V bursts) so
    // libwebp downscale + encoding runs once instead of N redundant times.
    if (dedup && cacheKey != 0) {
        if (auto keyIt = m_inFlightByCacheKey.find({nodeId, cacheKey});
            keyIt != m_inFlightByCacheKey.end()) {
            if (auto jobIt = m_inFlightImages.find({nodeId, keyIt->second});
                jobIt != m_inFlightImages.end()) {
                jobIt->second.coalescedTokens.push_back(tempToken);
                return;
            }
        }
        m_inFlightByCacheKey[{nodeId, cacheKey}] = tempToken;
    }

    m_inFlightImages[{nodeId, tempToken}] = InFlightImageJob{
        .imageCacheKey = (dedup ? cacheKey : 0),
        .encodedSize = QSize{},
        .coalescedTokens = {},
    };

    const QPointer<SessionController> self(this);
    const QImage imageCopy = image;

    (void)QtConcurrent::run(&m_imageWorkPool, [self, nodeId, tempToken, dedup, imageCopy]() {
        Result<EncodedImage> encoded = ImagePipeline::processAndEncode(imageCopy);
        if (!self) {
            return;
        }
        QMetaObject::invokeMethod(
            self.data(),
            [self, nodeId, tempToken, dedup, encoded = std::move(encoded)]() {
                if (!self) {
                    return;
                }
                if (!encoded.ok()) {
                    std::vector<int> coalesced;
                    if (auto jobIt = self->m_inFlightImages.find({nodeId, tempToken});
                        jobIt != self->m_inFlightImages.end()) {
                        if (jobIt->second.imageCacheKey != 0) {
                            self->m_inFlightByCacheKey.erase({nodeId, jobIt->second.imageCacheKey});
                        }
                        coalesced = std::move(jobIt->second.coalescedTokens);
                        self->m_inFlightImages.erase(jobIt);
                    }
                    emit self->imageInsertFailed(nodeId, tempToken, encoded.error);
                    for (const int extraToken : coalesced) {
                        emit self->imageInsertFailed(nodeId, extraToken, encoded.error);
                    }
                    return;
                }
                if (auto jobIt = self->m_inFlightImages.find({nodeId, tempToken});
                    jobIt != self->m_inFlightImages.end()) {
                    jobIt->second.encodedSize = QSize(encoded.value->width, encoded.value->height);
                }
                emit self->requestStoreImage(nodeId, tempToken, *encoded.value, dedup);
            },
            Qt::QueuedConnection);
    });
}

void SessionController::requestImageLoad(ImageId imageId) {
    requestImageLoadScaled(imageId, QSize{});
}

void SessionController::requestImageLoadScaled(ImageId imageId, const QSize& targetSize) {
    if (imageId <= 0) {
        return;
    }
    if (!m_inFlightImageLoads.emplace(imageId, targetSize).second) {
        return;
    }
    emit requestFetchImageBlob(imageId);
}

bool SessionController::hasInFlightImagesForNode(NodeId nodeId) const noexcept {
    const auto it = m_inFlightImages.lower_bound({nodeId, 0});
    return it != m_inFlightImages.end() && it->first.first == nodeId;
}

void SessionController::handleMinimized() {
    if (m_isMinimized) {
        return;
    }

    m_isMinimized = true;

    if (m_isDirty && m_activeNodeId.has_value()) {
        flushNow();
    }

    m_autoSaveTimer.stop();
    emit requestReleaseMemory();
}

void SessionController::handleRestored() {
    if (!m_isMinimized) {
        return;
    }

    m_isMinimized = false;
    if (m_sessionActive && !m_autoSaveTimer.isActive()) {
        m_autoSaveTimer.start();
    }
}

void SessionController::clearSession() {
    m_autoSaveTimer.stop();
    m_cache.clear();
    m_inFlightImages.clear();
    m_inFlightByCacheKey.clear();
    m_pendingBackgroundNodes.clear();
    m_inFlightImageLoads.clear();
    ++m_imageLoadGeneration;
    emit imageLoadsReset();

    m_sessionActive = false;
    m_isMinimized = false;
    m_activeNodeId.reset();
    m_pendingFetchNodeId.reset();
    m_savingNodeId.reset();
    m_pendingSavedContent = NodeContent{};
    m_isDirty = false;
    m_saveInFlight = false;
    ++m_editRevision;
    m_savingRevision = 0;
    m_lastSavedAt = QDateTime{};
    m_lastError.clear();

    setSaveState(SaveState::Clean);
}

std::optional<NodeId> SessionController::activeNodeId() const noexcept {
    return m_activeNodeId;
}

bool SessionController::isDirty() const noexcept {
    return m_isDirty;
}

bool SessionController::isSaveInFlight() const noexcept {
    return m_saveInFlight;
}

bool SessionController::isMinimized() const noexcept {
    return m_isMinimized;
}

bool SessionController::isAutoSaveTimerActive() const noexcept {
    return m_autoSaveTimer.isActive();
}

int SessionController::autoSaveIntervalMs() const noexcept {
    return m_autoSaveTimer.interval();
}

SessionController::SaveState SessionController::saveState() const noexcept {
    return m_saveState;
}

QDateTime SessionController::lastSavedAt() const noexcept {
    return m_lastSavedAt;
}

QString SessionController::lastError() const {
    return m_lastError;
}

const NoteCache& SessionController::cache() const noexcept {
    return m_cache;
}

void SessionController::onNodeContentLoaded(NodeId id, const NodeContent& content,
                                            const QString& error) {
    if (!error.isEmpty()) {
        if (m_pendingFetchNodeId.has_value() && *m_pendingFetchNodeId == id) {
            m_pendingFetchNodeId.reset();
            setSaveState(SaveState::Error, m_lastSavedAt, error);
            emit noteLoadFailed(id, error);
        }
        return;
    }

    if (m_pendingFetchNodeId.has_value() && *m_pendingFetchNodeId == id &&
        m_activeNodeId.has_value() && *m_activeNodeId == id) {
        m_cache.put(content);
        m_pendingFetchNodeId.reset();
        emit noteContentReady(id, content);
    }
}

void SessionController::onNodeSaved(NodeId id, bool ok, const QString& error) {
    const bool matchesInFlight = m_savingNodeId.has_value() && *m_savingNodeId == id;
    if (matchesInFlight) {
        m_saveInFlight = false;
        m_savingNodeId.reset();
    }

    if (!ok) {
        if (matchesInFlight && m_activeNodeId.has_value() && *m_activeNodeId == id) {
            m_isDirty = true;
        }
        setSaveState(SaveState::Error, m_lastSavedAt, error);
        emit saveFailed(id, error);
        emit nodeSaveCompleted(id, false, error);
        return;
    }

    const QDateTime now = QDateTime::currentDateTime();
    m_lastSavedAt = now;

    if (matchesInFlight) {
        const bool isCurrentActiveNode = m_activeNodeId.has_value() && *m_activeNodeId == id;
        const bool editedSinceSaveStarted =
            isCurrentActiveNode && (m_editRevision != m_savingRevision);

        if (!editedSinceSaveStarted) {
            const bool hasUnresolvedPending =
                m_pendingSavedContent.html.contains(QLatin1StringView("db://img/pending_")) ||
                m_pendingBackgroundNodes.contains(id);
            if (!hasUnresolvedPending) {
                m_cache.put(m_pendingSavedContent);
            }
            if (isCurrentActiveNode) {
                m_isDirty = false;
                setSaveState(SaveState::Saved, now);
            } else if (!m_isDirty) {
                setSaveState(SaveState::Saved, now);
            }
        } else {
            setSaveState(SaveState::Dirty, now);
        }
        m_pendingSavedContent = NodeContent{};
    }

    emit nodeSaveCompleted(id, true, QString{});
}

void SessionController::onImageStored(NodeId nodeId, int tempToken, ImageId finalId,
                                      const QString& error) {
    QSize dimensions;
    std::vector<int> coalesced;
    if (auto it = m_inFlightImages.find({nodeId, tempToken}); it != m_inFlightImages.end()) {
        dimensions = it->second.encodedSize;
        coalesced = std::move(it->second.coalescedTokens);
        if (it->second.imageCacheKey != 0) {
            m_inFlightByCacheKey.erase({nodeId, it->second.imageCacheKey});
        }
        m_inFlightImages.erase(it);
    }

    if (!error.isEmpty() || finalId <= 0) {
        const QString msg = error.isEmpty() ? QStringLiteral("Failed to store image") : error;
        emit imageInsertFailed(nodeId, tempToken, msg);
        for (const int extraToken : coalesced) {
            emit imageInsertFailed(nodeId, extraToken, msg);
        }
        if (!m_activeNodeId.has_value() || *m_activeNodeId != nodeId) {
            flushBackgroundNodeIfSettled(nodeId);
        }
        return;
    }

    emit imageReady(nodeId, tempToken, finalId, dimensions.width(), dimensions.height());
    for (const int extraToken : coalesced) {
        emit imageReady(nodeId, extraToken, finalId, dimensions.width(), dimensions.height());
    }

    if (!m_activeNodeId.has_value() || *m_activeNodeId != nodeId) {
        resolveBackgroundNodeToken(nodeId, tempToken, finalId);
        for (const int extraToken : coalesced) {
            resolveBackgroundNodeToken(nodeId, extraToken, finalId);
        }
        flushBackgroundNodeIfSettled(nodeId);
    } else if (!hasInFlightImagesForNode(nodeId)) {
        m_pendingBackgroundNodes.erase(nodeId);
    }
}

void SessionController::onImageBlobLoaded(ImageId imageId, const QByteArray& webpBlob) {
    const auto loadIt = m_inFlightImageLoads.find(imageId);
    if (loadIt == m_inFlightImageLoads.end()) {
        return;
    }
    const QSize targetSize = loadIt->second;
    if (webpBlob.isEmpty()) {
        m_inFlightImageLoads.erase(loadIt);
        emit imageLoadFailed(imageId, QStringLiteral("Image blob not found"));
        return;
    }

    const QPointer<SessionController> self(this);
    const std::uint64_t generation = m_imageLoadGeneration;

    (void)QtConcurrent::run(&m_imageWorkPool, [self, imageId, generation, targetSize, webpBlob]() {
        Result<QImage> decoded = ImagePipeline::decodeWebP(webpBlob, targetSize);
        if (!self) {
            return;
        }
        QMetaObject::invokeMethod(
            self.data(),
            [self, imageId, generation, decoded = std::move(decoded)]() {
                if (!self || self->m_imageLoadGeneration != generation) {
                    return;
                }
                self->m_inFlightImageLoads.erase(imageId);
                if (!decoded.ok() || decoded.value->isNull()) {
                    const QString err = decoded.error.isEmpty()
                                            ? QStringLiteral("Failed to decode WebP image")
                                            : decoded.error;
                    emit self->imageLoadFailed(imageId, err);
                    return;
                }
                emit self->imageDecoded(imageId, *decoded.value);
            },
            Qt::QueuedConnection);
    });
}

void SessionController::onAutoSaveTimeout() {
    if (!m_isDirty || !m_activeNodeId.has_value() || m_saveInFlight) {
        return;
    }
    flushNow();
}

void SessionController::setSaveState(SaveState state, const QDateTime& timestamp,
                                     const QString& errorMessage) {
    const bool changed =
        (m_saveState != state) || (m_lastError != errorMessage) || (state == SaveState::Saved);
    m_saveState = state;
    m_lastError = errorMessage;

    if (changed) {
        emit statusChanged(m_saveState, timestamp, m_lastError);
    }
}

void SessionController::resolveBackgroundNodeToken(NodeId nodeId, int tempToken, ImageId finalId) {
    auto it = m_pendingBackgroundNodes.find(nodeId);
    if (it == m_pendingBackgroundNodes.end()) {
        if (auto cached = m_cache.get(nodeId); cached.has_value()) {
            it = m_pendingBackgroundNodes.emplace(nodeId, *cached).first;
        } else {
            return;
        }
    }

    replacePendingTokenInHtml(it->second.html, tempToken, finalId);
    m_cache.put(it->second);
}

void SessionController::flushBackgroundNodeIfSettled(NodeId nodeId) {
    if (hasInFlightImagesForNode(nodeId)) {
        return;
    }

    auto it = m_pendingBackgroundNodes.find(nodeId);
    if (it == m_pendingBackgroundNodes.end()) {
        return;
    }

    NodeContent resolved = std::move(it->second);
    m_pendingBackgroundNodes.erase(it);
    m_cache.put(resolved);

    const std::vector<ImageId> imageIds = extractResolvedImageIds(resolved.html);
    emit requestSaveNodeContent(nodeId, resolved.html, resolved.plainText, imageIds);
}

} // namespace ste
