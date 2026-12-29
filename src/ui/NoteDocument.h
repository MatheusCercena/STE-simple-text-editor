#pragma once

#include "utils/Types.h"

#include <QHash>
#include <QImage>
#include <QTextDocument>
#include <QUrl>
#include <QVariant>

#include <cstddef>
#include <list>
#include <vector>

namespace ste {

class NoteDocument : public QTextDocument {
    Q_OBJECT

public:
    explicit NoteDocument(QObject* parent = nullptr);

    std::size_t imageCacheLimitBytes() const noexcept;
    void setImageCacheLimitBytes(std::size_t bytes);
    void clearImageCache();
    void registerDecodedImage(ImageId id, const QImage& image);
    void registerPendingImage(int tempToken, const QImage& image);
    QImage takePendingImage(int tempToken);
    bool resolvePendingImage(int tempToken, ImageId finalId);

    // Extracts unique, ordered ImageIds from <img src="db://img/<id>"> tags (ignoring pending_*).
    static std::vector<ImageId> extractImageIds(const QString& html);

    // Enforces NFR-21 default 1.25x proportional line spacing on all blocks.
    void applyDefaultLineSpacing();

    int appliedZoomPercent() const noexcept { return m_appliedZoomPercent; }
    void setAppliedZoomPercent(int percent) noexcept { m_appliedZoomPercent = percent; }

signals:
    void imageRequested(ImageId id);

protected:
    // Strictly accepts db://img/... ; returns empty variant for non-internal schemes.
    QVariant loadResource(int type, const QUrl& name) override;

private:
    struct CachedImageEntry {
        QImage image;
        std::size_t bytes = 0;
        std::list<ImageId>::iterator lruIt;
    };

    void applyDefaultLineSpacingToRange(int position, int charsAdded);
    void evictIfOverBudget();

    std::size_t m_imageCacheLimitBytes = 40ULL * 1024ULL * 1024ULL;
    std::size_t m_imageCacheUsedBytes = 0;
    std::list<ImageId> m_imageLruOrder;
    QHash<ImageId, CachedImageEntry> m_decodedImages;
    QHash<int, QImage> m_pendingImages;
    bool m_applyingLineSpacing = false;
    int m_appliedZoomPercent = 100;
};

} // namespace ste
