#include "ui/NoteDocument.h"

#include "utils/FontRegistry.h"

#include <QColor>
#include <QList>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextCursor>
#include <QTextFragment>
#include <QTextImageFormat>
#include <QtNumeric>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>

namespace ste {

namespace {

constexpr QLatin1StringView kInternalScheme("db");
constexpr QLatin1StringView kImageHost("img");
constexpr QLatin1StringView kPendingUnderscorePrefix("pending_");
constexpr QLatin1StringView kPendingSlashPrefix("pending/");
constexpr qsizetype kPlaceholderCacheLimitBytes = 256LL * 1024LL;
constexpr int kFallbackPlaceholderSizePx = 64;
// Match ~25% of 11pt Noto Sans line height (21px * 0.25 = 5.25px) without multiplying inline
// image heights by 1.25x (which would add 75-135px of empty space below images).
constexpr qreal kImageBlockLineDistancePx = 5.0;

bool isExactPositiveDigits(QStringView view) {
    if (view.isEmpty()) {
        return false;
    }
    for (const QChar ch : view) {
        if (!ch.isDigit()) {
            return false;
        }
    }
    return true;
}

bool blockContainsImage(const QTextBlock& block) {
    for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment frag = it.fragment();
        if (frag.isValid() && frag.charFormat().isImageFormat()) {
            return true;
        }
    }
    return false;
}

bool hasExpectedLineSpacing(const QTextBlock& block) {
    const QTextBlockFormat format = block.blockFormat();
    if (blockContainsImage(block)) {
        return format.lineHeightType() == QTextBlockFormat::LineDistanceHeight &&
               qFuzzyCompare(format.lineHeight(), kImageBlockLineDistancePx);
    }
    return format.lineHeightType() == QTextBlockFormat::ProportionalHeight &&
           qFuzzyCompare(format.lineHeight(), static_cast<qreal>(kDefaultLineHeightPercent));
}

QTextBlockFormat expectedLineSpacingFormat(const QTextBlock& block) {
    QTextBlockFormat format;
    if (blockContainsImage(block)) {
        format.setLineHeight(kImageBlockLineDistancePx, QTextBlockFormat::LineDistanceHeight);
    } else {
        format.setLineHeight(static_cast<qreal>(kDefaultLineHeightPercent),
                             QTextBlockFormat::ProportionalHeight);
    }
    return format;
}

qsizetype clampToQsizetype(std::size_t bytes) {
    constexpr std::size_t kMaxCost =
        static_cast<std::size_t>(std::numeric_limits<qsizetype>::max());
    return static_cast<qsizetype>(std::min(bytes, kMaxCost));
}

std::uint64_t placeholderSizeKey(const QSize& size) {
    const std::uint64_t w = static_cast<std::uint64_t>(static_cast<std::uint32_t>(size.width()));
    const std::uint64_t h = static_cast<std::uint64_t>(static_cast<std::uint32_t>(size.height()));
    return (w << 32U) | h;
}

QUrl imageUrlForId(ImageId id) {
    return QUrl(QStringLiteral("db://img/%1").arg(id));
}

QUrl pendingUrlForToken(int tempToken) {
    return QUrl(QStringLiteral("db://img/pending_%1").arg(tempToken));
}

} // namespace

NoteDocument::NoteDocument(QObject* parent) : QTextDocument(parent) {
    m_decodedImages.setMaxCost(clampToQsizetype(kDefaultImageCacheLimitBytes));
    m_placeholderCache.setMaxCost(kPlaceholderCacheLimitBytes);

    FontRegistry::ensureInitialized();
    setDefaultFont(FontRegistry::defaultFont(kDefaultFontPointSize));
    applyDefaultLineSpacing();

    connect(this, &QTextDocument::contentsChange, this,
            [this](int position, int /*charsRemoved*/, int charsAdded) {
                m_imageDimensionsIndexed = false;
                applyDefaultLineSpacingToRange(position, charsAdded);
            });
    // QTextDocument::setHtml() imports blocks without emitting contentsChange() for
    // the imported content, so ensure bulk loads (empty undo/redo stacks) also enforce NFR-21.
    connect(this, &QTextDocument::contentsChanged, this, [this]() {
        m_imageDimensionsIndexed = false;
        if (!m_applyingLineSpacing && m_autoLineSpacingEnabled && availableUndoSteps() == 0 &&
            availableRedoSteps() == 0) {
            applyDefaultLineSpacing();
        }
    });
}

std::size_t NoteDocument::imageCacheLimitBytes() const noexcept {
    return static_cast<std::size_t>(std::max<qsizetype>(0, m_decodedImages.maxCost()));
}

std::size_t NoteDocument::imageCacheUsedBytes() const noexcept {
    return static_cast<std::size_t>(std::max<qsizetype>(0, m_decodedImages.totalCost()));
}

void NoteDocument::setImageCacheLimitBytes(std::size_t bytes) {
    m_decodedImages.setMaxCost(clampToQsizetype(bytes));
    syncAttachedResources();
}

void NoteDocument::clearImageCache() {
    m_decodedImages.clear();
    m_placeholderCache.clear();
    m_pendingImages.clear();
    syncAttachedResources();
    for (const int token : m_attachedPendingTokens) {
        addResource(QTextDocument::ImageResource, pendingUrlForToken(token), QVariant{});
    }
    m_attachedPendingTokens.clear();
}

void NoteDocument::clearCachedLayouts() {
    for (QTextBlock block = begin(); block.isValid(); block = block.next()) {
        block.clearLayout();
    }
}

void NoteDocument::registerDecodedImage(ImageId id, const QImage& image) {
    if (id <= 0 || image.isNull()) {
        return;
    }

    if (const QImage* existing = m_decodedImages.object(id);
        existing != nullptr && existing->cacheKey() == image.cacheKey() &&
        m_attachedResourceIds.contains(id)) {
        return;
    }

    const qsizetype cost = std::max<qsizetype>(1, static_cast<qsizetype>(image.sizeInBytes()));
    if (cost > m_decodedImages.maxCost()) {
        m_decodedImages.remove(id);
        syncAttachedResources();
        return;
    }

    // QCache::insert always takes ownership of the passed pointer (deleting it if rejected).
    auto entry = std::make_unique<QImage>(image);
    if (m_decodedImages.insert(id, entry.release(), cost)) {
        // Publish into QTextDocument's explicit resource table so QTextDocument::resource()
        // serves the decoded image ahead of any previously cached placeholder in cachedResources.
        addResource(QTextDocument::ImageResource, imageUrlForId(id), QVariant::fromValue(image));
        m_attachedResourceIds.insert(id);
    }
    syncAttachedResources();
}

bool NoteDocument::hasDecodedImage(ImageId id) const {
    return id > 0 && m_decodedImages.contains(id);
}

QSize NoteDocument::decodedImageSize(ImageId id) const {
    if (id <= 0) {
        return {};
    }
    if (const QImage* cached = m_decodedImages.object(id); cached != nullptr) {
        return cached->size();
    }
    return {};
}

void NoteDocument::evictDecodedImage(ImageId id) {
    if (id <= 0) {
        return;
    }
    if (m_decodedImages.remove(id)) {
        syncAttachedResources();
    }
}

int NoteDocument::decodedImageCount() const noexcept {
    return static_cast<int>(m_decodedImages.count());
}

bool NoteDocument::retainOnlyDecodedImages(const QSet<ImageId>& keepIds) {
    bool removedAny = false;
    const QList<ImageId> keys = m_decodedImages.keys();
    for (const ImageId id : keys) {
        if (!keepIds.contains(id)) {
            removedAny = m_decodedImages.remove(id) || removedAny;
        }
    }
    if (removedAny) {
        syncAttachedResources();
    }
    return removedAny;
}

void NoteDocument::registerPendingImage(int tempToken, const QImage& image) {
    if (image.isNull()) {
        return;
    }
    m_pendingImages.insert(tempToken, image);
    addResource(QTextDocument::ImageResource, pendingUrlForToken(tempToken),
                QVariant::fromValue(image));
    m_attachedPendingTokens.insert(tempToken);
}

QImage NoteDocument::takePendingImage(int tempToken) {
    if (m_attachedPendingTokens.remove(tempToken)) {
        addResource(QTextDocument::ImageResource, pendingUrlForToken(tempToken), QVariant{});
    }
    return m_pendingImages.take(tempToken);
}

bool NoteDocument::resolvePendingImage(int tempToken, ImageId finalId) {
    if (finalId <= 0) {
        return false;
    }
    const QImage pending = takePendingImage(tempToken);
    if (pending.isNull()) {
        return false;
    }
    registerDecodedImage(finalId, pending);
    return true;
}

bool NoteDocument::containsImageId(ImageId id) const {
    if (id <= 0) {
        return false;
    }
    ensureImageDimensionsIndexed();
    return m_imageDimensions.contains(id);
}

QSize NoteDocument::imageDimensionsForId(ImageId id) const {
    if (id <= 0) {
        return {};
    }
    ensureImageDimensionsIndexed();
    return m_imageDimensions.value(id);
}

std::vector<ImageId> NoteDocument::referencedImageIds() const {
    ensureImageDimensionsIndexed();
    return m_orderedImageIds;
}

std::optional<ImageId> NoteDocument::parseImageId(const QUrl& url) {
    if (!url.isValid() || url.scheme().compare(kInternalScheme, Qt::CaseInsensitive) != 0 ||
        url.host().compare(kImageHost, Qt::CaseInsensitive) != 0) {
        return std::nullopt;
    }
    if (!url.query().isEmpty() || !url.fragment().isEmpty() || url.port() != -1 ||
        !url.userInfo().isEmpty()) {
        return std::nullopt;
    }

    QString path = url.path();
    if (!path.startsWith(QLatin1Char('/'))) {
        return std::nullopt;
    }
    path.remove(0, 1);
    if (!isExactPositiveDigits(path)) {
        return std::nullopt;
    }

    bool ok = false;
    const ImageId id = path.toLongLong(&ok);
    if (!ok || id <= 0) {
        return std::nullopt;
    }
    return id;
}

std::vector<ImageId> NoteDocument::extractImageIds(const QString& html) {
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
        const std::optional<ImageId> id = parseImageId(QUrl(rawUrl.trimmed()));
        if (id.has_value() && !seen.contains(*id)) {
            seen.insert(*id);
            ids.push_back(*id);
        }
    }
    return ids;
}

void NoteDocument::applyDefaultLineSpacing() {
    if (m_applyingLineSpacing) {
        return;
    }

    bool needsUpdate = false;
    for (QTextBlock block = begin(); block.isValid(); block = block.next()) {
        if (!hasExpectedLineSpacing(block)) {
            needsUpdate = true;
            break;
        }
    }
    if (!needsUpdate) {
        return;
    }

    m_applyingLineSpacing = true;
    const bool wasUndoEnabled = isUndoRedoEnabled();
    const bool wasModified = isModified();
    setUndoRedoEnabled(false);

    QTextCursor editCursor(this);
    editCursor.beginEditBlock();
    for (QTextBlock block = begin(); block.isValid(); block = block.next()) {
        if (!hasExpectedLineSpacing(block)) {
            editCursor.setPosition(block.position());
            editCursor.mergeBlockFormat(expectedLineSpacingFormat(block));
        }
    }
    editCursor.endEditBlock();

    setUndoRedoEnabled(wasUndoEnabled);
    setModified(wasModified);
    m_applyingLineSpacing = false;
}

QVariant NoteDocument::loadResource(int type, const QUrl& name) {
    // NFR-18: strictly permit only internal db://img/... resources.
    if (type != QTextDocument::ImageResource) {
        return {};
    }
    if (!name.isValid() || name.scheme().compare(kInternalScheme, Qt::CaseInsensitive) != 0 ||
        name.host().compare(kImageHost, Qt::CaseInsensitive) != 0) {
        return {};
    }
    if (!name.query().isEmpty() || !name.fragment().isEmpty() || name.port() != -1 ||
        !name.userInfo().isEmpty()) {
        return {};
    }

    QString path = name.path();
    if (!path.startsWith(QLatin1Char('/'))) {
        return {};
    }
    path.remove(0, 1);

    QStringView pendingTokenView;
    if (path.startsWith(kPendingUnderscorePrefix)) {
        pendingTokenView = QStringView(path).mid(kPendingUnderscorePrefix.size());
    } else if (path.startsWith(kPendingSlashPrefix)) {
        pendingTokenView = QStringView(path).mid(kPendingSlashPrefix.size());
    }

    if (!pendingTokenView.isNull()) {
        if (!isExactPositiveDigits(pendingTokenView)) {
            return {};
        }
        bool ok = false;
        const int tempToken = pendingTokenView.toInt(&ok);
        if (!ok) {
            return {};
        }
        auto pendingIt = m_pendingImages.constFind(tempToken);
        if (pendingIt != m_pendingImages.constEnd()) {
            return QVariant::fromValue(pendingIt.value());
        }
        return {};
    }

    const std::optional<ImageId> parsedId = parseImageId(name);
    if (!parsedId.has_value()) {
        return {};
    }
    const ImageId id = *parsedId;

    if (const QImage* cached = m_decodedImages.object(id); cached != nullptr) {
        return QVariant::fromValue(*cached);
    }

    emit imageRequested(id);

    // NFR-12: return a lightweight exact-dimension placeholder for unloaded document images
    // so QTextDocument layout preserves exact scrollbar geometry without blocking the UI thread.
    ensureImageDimensionsIndexed();
    auto dimIt = m_imageDimensions.constFind(id);
    if (dimIt == m_imageDimensions.constEnd()) {
        return {};
    }

    const QSize targetSize = dimIt.value().isValid()
                                 ? dimIt.value()
                                 : QSize(kFallbackPlaceholderSizePx, kFallbackPlaceholderSizePx);
    return QVariant::fromValue(placeholderForSize(targetSize));
}

void NoteDocument::applyLineSpacingToBlocks(QTextCursor& editCursor, int startBlockNum,
                                            int endBlockNum) {
    const int lastValid = std::max(0, blockCount() - 1);
    const int first = std::clamp(startBlockNum, 0, lastValid);
    const int last = std::clamp(endBlockNum, first, lastValid);

    const bool prevApplying = m_applyingLineSpacing;
    m_applyingLineSpacing = true;
    for (int blockNum = first; blockNum <= last; ++blockNum) {
        const QTextBlock block = findBlockByNumber(blockNum);
        if (block.isValid() && !hasExpectedLineSpacing(block)) {
            editCursor.setPosition(block.position());
            editCursor.mergeBlockFormat(expectedLineSpacingFormat(block));
        }
    }
    m_applyingLineSpacing = prevApplying;
}

void NoteDocument::applyDefaultLineSpacingToRange(int position, int charsAdded) {
    if (m_applyingLineSpacing || !m_autoLineSpacingEnabled) {
        return;
    }

    const int docEnd = std::max(0, characterCount() - 1);
    const int startPos = std::clamp(position, 0, docEnd);
    const int endPos = std::clamp(position + std::max(0, charsAdded), startPos, docEnd);

    QTextBlock firstBlock = findBlock(startPos);
    const QTextBlock lastBlock = findBlock(endPos);
    if (!firstBlock.isValid()) {
        return;
    }

    bool needsUpdate = false;
    for (QTextBlock block = firstBlock; block.isValid(); block = block.next()) {
        if (!hasExpectedLineSpacing(block)) {
            needsUpdate = true;
            break;
        }
        if (block == lastBlock) {
            break;
        }
    }
    if (!needsUpdate) {
        return;
    }

    m_applyingLineSpacing = true;
    const bool noHistoryYet = (availableUndoSteps() == 0 && availableRedoSteps() == 0);
    const bool wasUndoEnabled = isUndoRedoEnabled();
    const bool wasModified = isModified();

    if (noHistoryYet) {
        setUndoRedoEnabled(false);
        QTextCursor editCursor(this);
        editCursor.beginEditBlock();
        for (QTextBlock block = firstBlock; block.isValid(); block = block.next()) {
            if (!hasExpectedLineSpacing(block)) {
                editCursor.setPosition(block.position());
                editCursor.mergeBlockFormat(expectedLineSpacingFormat(block));
            }
            if (block == lastBlock) {
                break;
            }
        }
        editCursor.endEditBlock();
        setUndoRedoEnabled(wasUndoEnabled);
        setModified(wasModified);
    } else {
        QTextCursor editCursor(firstBlock);
        editCursor.joinPreviousEditBlock();
        for (QTextBlock block = firstBlock; block.isValid(); block = block.next()) {
            if (!hasExpectedLineSpacing(block)) {
                editCursor.setPosition(block.position());
                editCursor.mergeBlockFormat(expectedLineSpacingFormat(block));
            }
            if (block == lastBlock) {
                break;
            }
        }
        editCursor.endEditBlock();
    }
    m_applyingLineSpacing = false;
}

void NoteDocument::ensureImageDimensionsIndexed() const {
    if (m_imageDimensionsIndexed) {
        return;
    }

    m_imageDimensions.clear();
    m_orderedImageIds.clear();
    for (QTextBlock block = begin(); block.isValid(); block = block.next()) {
        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid() || !fragment.charFormat().isImageFormat()) {
                continue;
            }
            const QTextImageFormat imgFmt = fragment.charFormat().toImageFormat();
            const std::optional<ImageId> id = parseImageId(QUrl(imgFmt.name()));
            if (!id.has_value()) {
                continue;
            }

            QSize dims;
            if (imgFmt.width() > 0.0 && imgFmt.height() > 0.0) {
                dims = QSize(std::max(1, static_cast<int>(std::lround(imgFmt.width()))),
                             std::max(1, static_cast<int>(std::lround(imgFmt.height()))));
            }
            auto existing = m_imageDimensions.find(*id);
            if (existing == m_imageDimensions.end()) {
                m_imageDimensions.insert(*id, dims);
                m_orderedImageIds.push_back(*id);
            } else if (!existing.value().isValid()) {
                existing.value() = dims;
            } else if (dims.isValid()) {
                existing.value() = QSize(std::max(existing.value().width(), dims.width()),
                                         std::max(existing.value().height(), dims.height()));
            }
        }
    }
    m_orderedImageIds.shrink_to_fit();
    m_imageDimensionsIndexed = true;
}

QImage NoteDocument::placeholderForSize(const QSize& size) const {
    if (!size.isValid() || size.width() <= 0 || size.height() <= 0) {
        return {};
    }

    const std::uint64_t key = placeholderSizeKey(size);
    if (const QImage* cached = m_placeholderCache.object(key); cached != nullptr) {
        return *cached;
    }

    // 1-bit monochrome indexed image (32x smaller than ARGB32) with dark-theme fill + subtle frame.
    // Draw the 1px border directly on Format_Mono scanlines (MSB-first) to avoid QPainter
    // allocating a transient full-resolution ARGB32_Premultiplied shadow buffer (~3.6 MB for 720p).
    QImage placeholder(size, QImage::Format_Mono);
    placeholder.setColorCount(2);
    placeholder.setColor(0, qRgb(0x12, 0x12, 0x12));
    placeholder.setColor(1, qRgb(0x2A, 0x2A, 0x2A));
    placeholder.fill(0);

    const int width = size.width();
    const int height = size.height();
    if (width >= 2 && height >= 2) {
        const int fullBytes = width >> 3;
        const int remBits = width & 7;
        const auto trailingMask =
            (remBits > 0) ? static_cast<std::uint8_t>(0xFFU << (8 - remBits)) : std::uint8_t{0};

        auto fillSolidRow = [&](int y) {
            std::uint8_t* row = placeholder.scanLine(y);
            if (fullBytes > 0) {
                std::memset(row, 0xFF, static_cast<std::size_t>(fullBytes));
            }
            if (remBits > 0) {
                row[fullBytes] = trailingMask;
            }
        };

        fillSolidRow(0);
        fillSolidRow(height - 1);

        const int rightByte = (width - 1) >> 3;
        const auto rightBitMask = static_cast<std::uint8_t>(0x80U >> ((width - 1) & 7));
        for (int y = 1; y < height - 1; ++y) {
            std::uint8_t* row = placeholder.scanLine(y);
            row[0] |= std::uint8_t{0x80U};
            row[rightByte] |= rightBitMask;
        }
    }

    const qsizetype cost =
        std::max<qsizetype>(1, static_cast<qsizetype>(placeholder.sizeInBytes()));
    if (cost <= m_placeholderCache.maxCost()) {
        auto entry = std::make_unique<QImage>(placeholder);
        m_placeholderCache.insert(key, entry.release(), cost);
    }
    return placeholder;
}

void NoteDocument::syncAttachedResources() {
    for (auto it = m_attachedResourceIds.begin(); it != m_attachedResourceIds.end();) {
        if (!m_decodedImages.contains(*it)) {
            addResource(QTextDocument::ImageResource, imageUrlForId(*it), QVariant{});
            it = m_attachedResourceIds.erase(it);
        } else {
            ++it;
        }
    }
}

} // namespace ste
