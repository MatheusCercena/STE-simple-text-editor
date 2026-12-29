#include "ui/NoteDocument.h"

#include "utils/FontRegistry.h"

#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextCursor>
#include <QtNumeric>

#include <algorithm>

namespace ste {

namespace {

constexpr QLatin1StringView kInternalScheme("db");
constexpr QLatin1StringView kImageHost("img");
constexpr QLatin1StringView kPendingUnderscorePrefix("pending_");
constexpr QLatin1StringView kPendingSlashPrefix("pending/");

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

bool hasDefaultLineSpacing(const QTextBlockFormat& format) {
    return format.lineHeightType() == QTextBlockFormat::ProportionalHeight &&
           qFuzzyCompare(format.lineHeight(), static_cast<qreal>(kDefaultLineHeightPercent));
}

QTextBlockFormat defaultLineSpacingFormat() {
    QTextBlockFormat format;
    format.setLineHeight(static_cast<qreal>(kDefaultLineHeightPercent),
                         QTextBlockFormat::ProportionalHeight);
    return format;
}

} // namespace

NoteDocument::NoteDocument(QObject* parent) : QTextDocument(parent) {
    FontRegistry::ensureInitialized();
    setDefaultFont(FontRegistry::defaultFont(kDefaultFontPointSize));
    applyDefaultLineSpacing();

    connect(this, &QTextDocument::contentsChange, this,
            [this](int position, int /*charsRemoved*/, int charsAdded) {
                applyDefaultLineSpacingToRange(position, charsAdded);
            });
    // QTextDocument::setHtml() imports blocks without emitting contentsChange() for
    // the imported content, so ensure bulk loads (empty undo/redo stacks) also enforce NFR-21.
    connect(this, &QTextDocument::contentsChanged, this, [this]() {
        if (!m_applyingLineSpacing && availableUndoSteps() == 0 && availableRedoSteps() == 0) {
            applyDefaultLineSpacing();
        }
    });
}

std::size_t NoteDocument::imageCacheLimitBytes() const noexcept {
    return m_imageCacheLimitBytes;
}

void NoteDocument::setImageCacheLimitBytes(std::size_t bytes) {
    m_imageCacheLimitBytes = bytes;
    evictIfOverBudget();
}

void NoteDocument::clearImageCache() {
    m_decodedImages.clear();
    m_imageLruOrder.clear();
    m_imageCacheUsedBytes = 0;
    m_pendingImages.clear();
}

void NoteDocument::registerDecodedImage(ImageId id, const QImage& image) {
    if (id <= 0 || image.isNull()) {
        return;
    }

    const std::size_t imageBytes =
        std::max<std::size_t>(1, static_cast<std::size_t>(image.sizeInBytes()));

    auto existing = m_decodedImages.find(id);
    if (existing != m_decodedImages.end()) {
        m_imageCacheUsedBytes -= existing->bytes;
        m_imageLruOrder.erase(existing->lruIt);
        m_decodedImages.erase(existing);
    }

    if (imageBytes > m_imageCacheLimitBytes) {
        return;
    }

    m_imageLruOrder.push_front(id);
    m_decodedImages.insert(id, CachedImageEntry{
                                   .image = image,
                                   .bytes = imageBytes,
                                   .lruIt = m_imageLruOrder.begin(),
                               });
    m_imageCacheUsedBytes += imageBytes;
    evictIfOverBudget();
}

void NoteDocument::registerPendingImage(int tempToken, const QImage& image) {
    if (image.isNull()) {
        return;
    }
    m_pendingImages.insert(tempToken, image);
}

QImage NoteDocument::takePendingImage(int tempToken) {
    return m_pendingImages.take(tempToken);
}

bool NoteDocument::resolvePendingImage(int tempToken, ImageId finalId) {
    if (finalId <= 0) {
        return false;
    }
    const QImage pending = m_pendingImages.take(tempToken);
    if (pending.isNull()) {
        return false;
    }
    registerDecodedImage(finalId, pending);
    return true;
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
        const QUrl url(rawUrl.trimmed());
        if (!url.isValid() || url.scheme().compare(kInternalScheme, Qt::CaseInsensitive) != 0 ||
            url.host().compare(kImageHost, Qt::CaseInsensitive) != 0) {
            continue;
        }
        if (!url.query().isEmpty() || !url.fragment().isEmpty() || url.port() != -1 ||
            !url.userInfo().isEmpty()) {
            continue;
        }

        QString path = url.path();
        if (!path.startsWith(QLatin1Char('/'))) {
            continue;
        }
        path.remove(0, 1);
        if (!isExactPositiveDigits(path)) {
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

void NoteDocument::applyDefaultLineSpacing() {
    if (m_applyingLineSpacing) {
        return;
    }

    bool needsUpdate = false;
    for (QTextBlock block = begin(); block.isValid(); block = block.next()) {
        if (!hasDefaultLineSpacing(block.blockFormat())) {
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

    const QTextBlockFormat lineSpacing = defaultLineSpacingFormat();
    for (QTextBlock block = begin(); block.isValid(); block = block.next()) {
        if (!hasDefaultLineSpacing(block.blockFormat())) {
            QTextCursor cursor(block);
            cursor.mergeBlockFormat(lineSpacing);
        }
    }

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

    if (!isExactPositiveDigits(path)) {
        return {};
    }

    bool ok = false;
    const ImageId id = path.toLongLong(&ok);
    if (!ok || id <= 0) {
        return {};
    }

    auto cachedIt = m_decodedImages.find(id);
    if (cachedIt != m_decodedImages.end()) {
        m_imageLruOrder.splice(m_imageLruOrder.begin(), m_imageLruOrder, cachedIt->lruIt);
        cachedIt->lruIt = m_imageLruOrder.begin();
        return QVariant::fromValue(cachedIt->image);
    }

    emit imageRequested(id);
    return {};
}

void NoteDocument::applyDefaultLineSpacingToRange(int position, int charsAdded) {
    if (m_applyingLineSpacing) {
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
        if (!hasDefaultLineSpacing(block.blockFormat())) {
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

    const QTextBlockFormat lineSpacing = defaultLineSpacingFormat();
    if (noHistoryYet) {
        setUndoRedoEnabled(false);
        for (QTextBlock block = firstBlock; block.isValid(); block = block.next()) {
            if (!hasDefaultLineSpacing(block.blockFormat())) {
                QTextCursor cursor(block);
                cursor.mergeBlockFormat(lineSpacing);
            }
            if (block == lastBlock) {
                break;
            }
        }
        setUndoRedoEnabled(wasUndoEnabled);
        setModified(wasModified);
    } else {
        QTextCursor editCursor(firstBlock);
        editCursor.joinPreviousEditBlock();
        for (QTextBlock block = firstBlock; block.isValid(); block = block.next()) {
            if (!hasDefaultLineSpacing(block.blockFormat())) {
                editCursor.setPosition(block.position());
                editCursor.mergeBlockFormat(lineSpacing);
            }
            if (block == lastBlock) {
                break;
            }
        }
        editCursor.endEditBlock();
    }
    m_applyingLineSpacing = false;
}

void NoteDocument::evictIfOverBudget() {
    while (m_imageCacheUsedBytes > m_imageCacheLimitBytes && !m_imageLruOrder.empty()) {
        const ImageId oldestId = m_imageLruOrder.back();
        m_imageLruOrder.pop_back();
        auto it = m_decodedImages.find(oldestId);
        if (it != m_decodedImages.end()) {
            m_imageCacheUsedBytes -= it->bytes;
            m_decodedImages.erase(it);
        }
    }
}

} // namespace ste
