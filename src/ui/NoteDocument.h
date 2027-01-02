#pragma once

#include "utils/Types.h"

#include <QCache>
#include <QHash>
#include <QImage>
#include <QSet>
#include <QSize>
#include <QTextDocument>
#include <QUrl>
#include <QVariant>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace ste {

class NoteDocument : public QTextDocument {
    Q_OBJECT

public:
    static constexpr std::size_t kDefaultImageCacheLimitBytes = 15ULL * 1024ULL * 1024ULL;
    static constexpr std::size_t kMinRecommendedImageCacheBytes = 10ULL * 1024ULL * 1024ULL;
    static constexpr std::size_t kMaxRecommendedImageCacheBytes = 15ULL * 1024ULL * 1024ULL;

    explicit NoteDocument(QObject* parent = nullptr);

    std::size_t imageCacheLimitBytes() const noexcept;
    std::size_t imageCacheUsedBytes() const noexcept;
    void setImageCacheLimitBytes(std::size_t bytes);
    void clearImageCache();
    void clearCachedLayouts();
    void registerDecodedImage(ImageId id, const QImage& image);
    bool hasDecodedImage(ImageId id) const;
    QSize decodedImageSize(ImageId id) const;
    void evictDecodedImage(ImageId id);
    int decodedImageCount() const noexcept;
    bool retainOnlyDecodedImages(const QSet<ImageId>& keepIds);

    void registerPendingImage(int tempToken, const QImage& image);
    QImage takePendingImage(int tempToken);
    bool resolvePendingImage(int tempToken, ImageId finalId);
    int pendingImageCount() const noexcept { return static_cast<int>(m_pendingImages.size()); }

    bool containsImageId(ImageId id) const;
    QSize imageDimensionsForId(ImageId id) const;
    std::vector<ImageId> referencedImageIds() const;

    // Parses a strict db://img/<positive-id> URL; returns std::nullopt for pending_* or external
    // schemes (NFR-18).
    static std::optional<ImageId> parseImageId(const QUrl& url);

    // Extracts unique, ordered ImageIds from <img src="db://img/<id>"> tags (ignoring pending_*).
    static std::vector<ImageId> extractImageIds(const QString& html);

    // Enforces NFR-21 default 1.25x proportional line spacing on text blocks and
    // compact LineDistanceHeight on image-bearing blocks.
    void applyDefaultLineSpacing();
    void applyLineSpacingToBlocks(QTextCursor& editCursor, int startBlockNum, int endBlockNum);
    void setAutoLineSpacingEnabled(bool enabled) noexcept { m_autoLineSpacingEnabled = enabled; }
    bool isAutoLineSpacingEnabled() const noexcept { return m_autoLineSpacingEnabled; }

    int appliedZoomPercent() const noexcept { return m_appliedZoomPercent; }
    void setAppliedZoomPercent(int percent) noexcept { m_appliedZoomPercent = percent; }

signals:
    void imageRequested(ImageId id);

protected:
    // Strictly accepts db://img/... ; returns empty variant for non-internal schemes.
    QVariant loadResource(int type, const QUrl& name) override;

private:
    void applyDefaultLineSpacingToRange(int position, int charsAdded);
    void ensureImageDimensionsIndexed() const;
    QImage placeholderForSize(const QSize& size) const;
    void syncAttachedResources();

    QCache<ImageId, QImage> m_decodedImages;
    QSet<ImageId> m_attachedResourceIds;
    QSet<int> m_attachedPendingTokens;
    mutable QCache<std::uint64_t, QImage> m_placeholderCache;
    mutable QHash<ImageId, QSize> m_imageDimensions;
    mutable std::vector<ImageId> m_orderedImageIds;
    mutable bool m_imageDimensionsIndexed = false;
    QHash<int, QImage> m_pendingImages;
    bool m_applyingLineSpacing = false;
    bool m_autoLineSpacingEnabled = true;
    int m_appliedZoomPercent = 100;
};

} // namespace ste
