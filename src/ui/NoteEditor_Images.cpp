#include "ui/NoteDocument.h"
#include "ui/NoteEditor.h"

#include <QAbstractTextDocumentLayout>
#include <QAction>
#include <QColor>
#include <QCursor>
#include <QFont>
#include <QFontMetrics>
#include <QMenu>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QRectF>
#include <QResizeEvent>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextFragment>
#include <QTextImageFormat>
#include <QTextLayout>
#include <QTextLine>
#include <QUrl>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace ste {

namespace {

constexpr int kMinInlineImageSizePx = 32;
constexpr int kMaxInlineImageResizePx = 4096;
constexpr qreal kResizeHandleSizePx = 10.0;
constexpr qreal kResizeHandleHitSizePx = 14.0;

QSizeF resolveInlineImageSize(const NoteDocument* doc, const QTextImageFormat& imgFmt,
                              qreal laidOutWidth, qreal laidOutHeight) {
    qreal width = imgFmt.hasProperty(QTextFormat::ImageWidth) ? imgFmt.width() : 0.0;
    qreal height = imgFmt.hasProperty(QTextFormat::ImageHeight) ? imgFmt.height() : 0.0;

    if ((width <= 0.0 || height <= 0.0) && doc != nullptr) {
        const QUrl url(imgFmt.name());
        if (const std::optional<ImageId> id = NoteDocument::parseImageId(url); id.has_value()) {
            const QSize indexed = doc->imageDimensionsForId(*id);
            if (indexed.isValid()) {
                if (width <= 0.0) {
                    width = static_cast<qreal>(indexed.width());
                }
                if (height <= 0.0) {
                    height = static_cast<qreal>(indexed.height());
                }
            }
        }
        if (width <= 0.0 || height <= 0.0) {
            const QVariant res = doc->resource(QTextDocument::ImageResource, url);
            const QImage img = qvariant_cast<QImage>(res);
            if (!img.isNull()) {
                if (width <= 0.0) {
                    width = static_cast<qreal>(img.width());
                }
                if (height <= 0.0) {
                    height = static_cast<qreal>(img.height());
                }
            }
        }
    }

    if (width <= 0.0) {
        width = laidOutWidth;
    }
    if (height <= 0.0) {
        height = laidOutHeight;
    }
    return {width, height};
}

QRectF computeInlineImageViewportRect(const NoteEditor* editor, const NoteDocument* doc,
                                      QAbstractTextDocumentLayout* layout, const QTextBlock& block,
                                      int docPosition, const QTextImageFormat& imgFmt,
                                      QSizeF* logicalSizeOut = nullptr) {
    if (editor == nullptr || doc == nullptr || layout == nullptr || !block.isValid()) {
        return {};
    }

    const QTextLayout* blockLayout = block.layout();
    if (blockLayout == nullptr || blockLayout->lineCount() <= 0) {
        return {};
    }

    const int posInBlock = docPosition - block.position();
    if (posInBlock < 0 || posInBlock >= block.length()) {
        return {};
    }

    const QTextLine line = blockLayout->lineForTextPosition(posInBlock);
    if (!line.isValid()) {
        return {};
    }

    const QRectF blockRect = layout->blockBoundingRect(block);
    const qreal x1 = line.cursorToX(posInBlock);
    const qreal x2 = line.cursorToX(posInBlock + 1);
    const QSizeF size = resolveInlineImageSize(doc, imgFmt, std::abs(x2 - x1), line.height());
    if (size.width() <= 0.0 || size.height() <= 0.0) {
        return {};
    }

    if (logicalSizeOut != nullptr) {
        *logicalSizeOut = size;
    }

    const qreal left = blockRect.left() + std::min(x1, x2);
    const qreal baseline = blockRect.top() + line.y() + line.ascent();
    const qreal top = std::max(blockRect.top() + line.y(), baseline - size.height());

    const qreal scrollX = (editor->horizontalScrollBar() != nullptr)
                              ? static_cast<qreal>(editor->horizontalScrollBar()->value())
                              : 0.0;
    const qreal scrollY = (editor->verticalScrollBar() != nullptr)
                              ? static_cast<qreal>(editor->verticalScrollBar()->value())
                              : 0.0;

    return QRectF(left - scrollX, top - scrollY, size.width(), size.height());
}

QRectF centeredSquare(const QPointF& center, qreal side) {
    const qreal half = side * 0.5;
    return QRectF(center.x() - half, center.y() - half, side, side);
}

std::vector<ImageId> collectOrderedVisibleImageIds(const NoteEditor* editor, NoteDocument* doc,
                                                   QSet<ImageId>& seenOut) {
    std::vector<ImageId> ordered;
    seenOut.clear();
    if (editor == nullptr || doc == nullptr) {
        return ordered;
    }

    QAbstractTextDocumentLayout* layout = doc->documentLayout();
    if (layout == nullptr) {
        return ordered;
    }

    // Ensure document geometry is laid out before querying block bounding rectangles.
    (void)layout->documentSize();

    const QScrollBar* vbar = editor->verticalScrollBar();
    const qreal scrollY = (vbar != nullptr) ? static_cast<qreal>(vbar->value()) : 0.0;
    qreal viewportH =
        (editor->viewport() != nullptr) ? static_cast<qreal>(editor->viewport()->height()) : 0.0;
    if (viewportH <= 0.0) {
        viewportH = static_cast<qreal>(editor->height());
    }
    if (viewportH <= 0.0) {
        viewportH = 1.0;
    }

    // NFR-12: visible viewport plus 1-screen vertical margin above and below.
    const qreal minY = scrollY - viewportH;
    const qreal maxY = scrollY + (viewportH * 2.0);

    for (QTextBlock block = doc->begin(); block.isValid(); block = block.next()) {
        const QRectF blockRect = layout->blockBoundingRect(block);
        if (blockRect.bottom() < minY) {
            continue;
        }
        if (blockRect.top() > maxY) {
            break;
        }

        const QTextLayout* blockLayout = block.layout();
        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid() || !fragment.charFormat().isImageFormat()) {
                continue;
            }
            const QTextImageFormat imgFmt = fragment.charFormat().toImageFormat();
            const std::optional<ImageId> id = NoteDocument::parseImageId(QUrl(imgFmt.name()));
            if (!id.has_value()) {
                continue;
            }

            if (blockLayout != nullptr && blockLayout->lineCount() > 0) {
                const int fragStart = fragment.position() - block.position();
                const int fragEnd = fragStart + std::max(1, fragment.length()) - 1;
                const QTextLine firstLine = blockLayout->lineForTextPosition(fragStart);
                const QTextLine lastLine =
                    (fragEnd > fragStart) ? blockLayout->lineForTextPosition(fragEnd) : firstLine;
                if (firstLine.isValid() && lastLine.isValid()) {
                    const qreal spanTop = blockRect.top() + firstLine.y();
                    const qreal spanBottom = blockRect.top() + lastLine.y() + lastLine.height();
                    if (spanBottom < minY || spanTop > maxY) {
                        continue;
                    }
                }
            }

            if (!seenOut.contains(*id)) {
                seenOut.insert(*id);
                ordered.push_back(*id);
            }
        }
    }

    return ordered;
}

} // namespace

QSet<ImageId> NoteEditor::visibleImageIds() const {
    QSet<ImageId> visible;
    (void)collectOrderedVisibleImageIds(this, m_noteDocument, visible);
    return visible;
}

void NoteEditor::triggerVisibleImagesLoad() {
    if (m_noteDocument == nullptr || m_updatingVisibleImages) {
        return;
    }
    const QScopedValueRollback<bool> guard(m_updatingVisibleImages, true);

    QSet<ImageId> visibleIds;
    const std::vector<ImageId> orderedIds =
        collectOrderedVisibleImageIds(this, m_noteDocument, visibleIds);

    // Unload distant decoded images outside the extended viewport on long notes (NFR-12).
    m_noteDocument->retainOnlyDecodedImages(visibleIds);

    for (auto it = m_requestedImageIds.begin(); it != m_requestedImageIds.end();) {
        if (!visibleIds.contains(*it)) {
            it = m_requestedImageIds.erase(it);
        } else {
            ++it;
        }
    }

    for (const ImageId id : orderedIds) {
        if (m_noteDocument->hasDecodedImage(id)) {
            m_requestedImageIds.remove(id);
            continue;
        }
        if (m_requestedImageIds.contains(id)) {
            continue;
        }
        m_requestedImageIds.insert(id);
        emit imageLoadRequested(id);
    }
}

void NoteEditor::resetPendingImageLoadRequests() {
    m_requestedImageIds.clear();
}

void NoteEditor::applyDecodedImage(ImageId id, const QImage& image) {
    m_requestedImageIds.remove(id);
    if (m_noteDocument == nullptr || id <= 0 || image.isNull()) {
        return;
    }
    if (!m_noteDocument->containsImageId(id)) {
        return;
    }

    m_noteDocument->registerDecodedImage(id, image);
    if (viewport() != nullptr) {
        viewport()->update();
    }
}

void NoteEditor::markImageLoadFailed(ImageId id) {
    m_requestedImageIds.remove(id);
}

void NoteEditor::resizeEvent(QResizeEvent* event) {
    QTextEdit::resizeEvent(event);
    triggerVisibleImagesLoad();
}

int NoteEditor::replaceInlineImage(int docPosition, const QImage& image) {
    if (m_noteDocument == nullptr || docPosition < 0 || image.isNull()) {
        return 0;
    }

    const QTextBlock block = m_noteDocument->findBlock(docPosition);
    if (!block.isValid()) {
        return 0;
    }

    const int posInBlock = docPosition - block.position();
    const QString blockText = block.text();
    if (posInBlock < 0 || posInBlock >= blockText.size() ||
        blockText.at(posInBlock) != QChar::ObjectReplacementCharacter) {
        return 0;
    }

    bool isImageAtPos = false;
    for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        if (!fragment.isValid()) {
            continue;
        }
        if (docPosition >= fragment.position() &&
            docPosition < fragment.position() + fragment.length()) {
            isImageAtPos = fragment.charFormat().isImageFormat();
            break;
        }
    }
    if (!isImageAtPos) {
        return 0;
    }

    const QImage normalized = normalizeInlineImage(image);
    if (normalized.isNull()) {
        return 0;
    }

    const int tempToken = m_nextPendingImageToken++;
    m_noteDocument->registerPendingImage(tempToken, normalized);

    QTextImageFormat updatedFormat;
    updatedFormat.setName(QStringLiteral("db://img/pending_%1").arg(tempToken));
    updatedFormat.setWidth(static_cast<qreal>(normalized.width()));
    updatedFormat.setHeight(static_cast<qreal>(normalized.height()));

    {
        const QScopedValueRollback<bool> suppressGuard(m_suppressClearSelectionOnCursorChange,
                                                       true);
        QTextCursor editCursor(m_noteDocument);
        editCursor.beginEditBlock();
        editCursor.setPosition(docPosition);
        editCursor.setPosition(docPosition + 1, QTextCursor::KeepAnchor);
        editCursor.setCharFormat(updatedFormat);
        editCursor.endEditBlock();
    }

    if (viewport() != nullptr) {
        viewport()->update();
    }

    emit imageInsertRequested(tempToken, normalized);
    return tempToken;
}

bool NoteEditor::hasSelectedImage() const noexcept {
    return m_selectedImagePosition >= 0;
}

int NoteEditor::selectedImagePosition() const noexcept {
    return m_selectedImagePosition;
}

QRectF NoteEditor::selectedImageViewportRect() const {
    if (m_selectedImagePosition < 0) {
        return {};
    }
    if (m_resizingImage) {
        return m_resizePreviewRect;
    }
    const std::optional<InlineImageHit> hit = inlineImageAtPosition(m_selectedImagePosition);
    return hit.has_value() ? hit->viewportRect : QRectF{};
}

void NoteEditor::clearImageSelection() {
    const bool hadState = (m_selectedImagePosition >= 0 || m_resizingImage);
    m_selectedImagePosition = -1;
    m_activeResizeHandle = ResizeHandle::None;
    m_resizingImage = false;
    m_resizeOriginRect = {};
    m_resizeOriginSize = {};
    m_resizePreviewRect = {};
    m_resizePreviewSize = {};
    if (m_hasResizeHoverCursor && viewport() != nullptr) {
        viewport()->setCursor(Qt::IBeamCursor);
        m_hasResizeHoverCursor = false;
    }
    if (hadState && viewport() != nullptr) {
        viewport()->update();
    }
}

std::optional<NoteEditor::InlineImageHit> NoteEditor::inlineImageAtPosition(int docPosition) const {
    if (m_noteDocument == nullptr || docPosition < 0) {
        return std::nullopt;
    }

    QAbstractTextDocumentLayout* layout = m_noteDocument->documentLayout();
    if (layout == nullptr) {
        return std::nullopt;
    }
    (void)layout->documentSize();

    const QTextBlock block = m_noteDocument->findBlock(docPosition);
    if (!block.isValid()) {
        return std::nullopt;
    }

    const int posInBlock = docPosition - block.position();
    const QString blockText = block.text();
    if (posInBlock < 0 || posInBlock >= blockText.size() ||
        blockText.at(posInBlock) != QChar::ObjectReplacementCharacter) {
        return std::nullopt;
    }

    for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        if (!fragment.isValid()) {
            continue;
        }
        if (docPosition < fragment.position() ||
            docPosition >= fragment.position() + fragment.length()) {
            continue;
        }
        if (!fragment.charFormat().isImageFormat()) {
            return std::nullopt;
        }
        const QTextImageFormat imgFmt = fragment.charFormat().toImageFormat();
        QSizeF logicalSize;
        const QRectF rect = computeInlineImageViewportRect(this, m_noteDocument, layout, block,
                                                           docPosition, imgFmt, &logicalSize);
        if (!rect.isValid()) {
            return std::nullopt;
        }
        const ImageId id = NoteDocument::parseImageId(QUrl(imgFmt.name())).value_or(0);
        return InlineImageHit{
            .docPosition = docPosition,
            .imageId = id,
            .viewportRect = rect,
            .logicalSize = logicalSize,
        };
    }

    return std::nullopt;
}

std::optional<NoteEditor::InlineImageHit>
NoteEditor::hitTestInlineImage(const QPointF& viewportPos) const {
    if (m_noteDocument == nullptr) {
        return std::nullopt;
    }

    QAbstractTextDocumentLayout* layout = m_noteDocument->documentLayout();
    if (layout == nullptr) {
        return std::nullopt;
    }
    (void)layout->documentSize();

    const qreal scrollY =
        (verticalScrollBar() != nullptr) ? static_cast<qreal>(verticalScrollBar()->value()) : 0.0;
    const qreal docY = viewportPos.y() + scrollY;

    for (QTextBlock block = m_noteDocument->begin(); block.isValid(); block = block.next()) {
        const QRectF blockRect = layout->blockBoundingRect(block);
        if (blockRect.bottom() < docY) {
            continue;
        }
        if (blockRect.top() > docY) {
            break;
        }

        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid() || !fragment.charFormat().isImageFormat()) {
                continue;
            }
            const QTextImageFormat imgFmt = fragment.charFormat().toImageFormat();
            const ImageId id = NoteDocument::parseImageId(QUrl(imgFmt.name())).value_or(0);
            for (int offset = 0; offset < fragment.length(); ++offset) {
                const int docPos = fragment.position() + offset;
                QSizeF logicalSize;
                const QRectF rect = computeInlineImageViewportRect(
                    this, m_noteDocument, layout, block, docPos, imgFmt, &logicalSize);
                if (rect.isValid() && rect.contains(viewportPos)) {
                    return InlineImageHit{
                        .docPosition = docPos,
                        .imageId = id,
                        .viewportRect = rect,
                        .logicalSize = logicalSize,
                    };
                }
            }
        }
    }

    return std::nullopt;
}

NoteEditor::ResizeHandle NoteEditor::hitTestResizeHandle(const QRectF& imageRect,
                                                         const QPointF& viewportPos) const {
    if (!imageRect.isValid()) {
        return ResizeHandle::None;
    }

    const std::array<std::pair<ResizeHandle, QPointF>, 4> handles = {{
        {ResizeHandle::BottomRight, imageRect.bottomRight()},
        {ResizeHandle::BottomLeft, imageRect.bottomLeft()},
        {ResizeHandle::TopRight, imageRect.topRight()},
        {ResizeHandle::TopLeft, imageRect.topLeft()},
    }};

    for (const auto& [handle, corner] : handles) {
        if (centeredSquare(corner, kResizeHandleHitSizePx).contains(viewportPos)) {
            return handle;
        }
    }
    return ResizeHandle::None;
}

void NoteEditor::updateResizeHoverCursor(const QPointF& viewportPos) {
    if (viewport() == nullptr) {
        return;
    }
    if (m_selectedImagePosition < 0) {
        if (m_hasResizeHoverCursor) {
            viewport()->setCursor(Qt::IBeamCursor);
            m_hasResizeHoverCursor = false;
        }
        return;
    }

    const std::optional<InlineImageHit> hit = inlineImageAtPosition(m_selectedImagePosition);
    if (!hit.has_value()) {
        clearImageSelection();
        return;
    }

    const ResizeHandle handle = hitTestResizeHandle(hit->viewportRect, viewportPos);
    if (handle == ResizeHandle::TopLeft || handle == ResizeHandle::BottomRight) {
        viewport()->setCursor(Qt::SizeFDiagCursor);
        m_hasResizeHoverCursor = true;
    } else if (handle == ResizeHandle::TopRight || handle == ResizeHandle::BottomLeft) {
        viewport()->setCursor(Qt::SizeBDiagCursor);
        m_hasResizeHoverCursor = true;
    } else if (m_hasResizeHoverCursor) {
        viewport()->setCursor(Qt::IBeamCursor);
        m_hasResizeHoverCursor = false;
    }
}

void NoteEditor::updateResizePreview(const QPointF& viewportPos) {
    const qreal origW = std::max<qreal>(1.0, m_resizeOriginSize.width());
    const qreal origH = std::max<qreal>(1.0, m_resizeOriginSize.height());

    qreal dx = origW;
    qreal dy = origH;
    switch (m_activeResizeHandle) {
    case ResizeHandle::BottomRight:
        dx = viewportPos.x() - m_resizeOriginRect.left();
        dy = viewportPos.y() - m_resizeOriginRect.top();
        break;
    case ResizeHandle::BottomLeft:
        dx = m_resizeOriginRect.right() - viewportPos.x();
        dy = viewportPos.y() - m_resizeOriginRect.top();
        break;
    case ResizeHandle::TopRight:
        dx = viewportPos.x() - m_resizeOriginRect.left();
        dy = m_resizeOriginRect.bottom() - viewportPos.y();
        break;
    case ResizeHandle::TopLeft:
        dx = m_resizeOriginRect.right() - viewportPos.x();
        dy = m_resizeOriginRect.bottom() - viewportPos.y();
        break;
    case ResizeHandle::None:
        return;
    }

    const double scaleX = static_cast<double>(dx) / static_cast<double>(origW);
    const double scaleY = static_cast<double>(dy) / static_cast<double>(origH);
    const double rawScale = (std::abs(scaleX - 1.0) >= std::abs(scaleY - 1.0)) ? scaleX : scaleY;

    const double minScale = std::max(static_cast<double>(kMinInlineImageSizePx) / origW,
                                     static_cast<double>(kMinInlineImageSizePx) / origH);
    const double maxScale = std::min(static_cast<double>(kMaxInlineImageResizePx) / origW,
                                     static_cast<double>(kMaxInlineImageResizePx) / origH);
    const double clampedScale = std::clamp(rawScale, minScale, std::max(minScale, maxScale));

    const int newW =
        std::max(kMinInlineImageSizePx, static_cast<int>(std::lround(origW * clampedScale)));
    const int newH =
        std::max(kMinInlineImageSizePx, static_cast<int>(std::lround(origH * clampedScale)));
    m_resizePreviewSize = QSize(newW, newH);

    const qreal w = static_cast<qreal>(newW);
    const qreal h = static_cast<qreal>(newH);
    switch (m_activeResizeHandle) {
    case ResizeHandle::BottomRight:
        m_resizePreviewRect = QRectF(m_resizeOriginRect.left(), m_resizeOriginRect.top(), w, h);
        break;
    case ResizeHandle::BottomLeft:
        m_resizePreviewRect =
            QRectF(m_resizeOriginRect.right() - w, m_resizeOriginRect.top(), w, h);
        break;
    case ResizeHandle::TopRight:
        m_resizePreviewRect =
            QRectF(m_resizeOriginRect.left(), m_resizeOriginRect.bottom() - h, w, h);
        break;
    case ResizeHandle::TopLeft:
        m_resizePreviewRect =
            QRectF(m_resizeOriginRect.right() - w, m_resizeOriginRect.bottom() - h, w, h);
        break;
    case ResizeHandle::None:
        break;
    }
}

void NoteEditor::commitImageResize() {
    if (m_noteDocument == nullptr || m_selectedImagePosition < 0 ||
        !m_resizePreviewSize.isValid()) {
        return;
    }

    const int origW = static_cast<int>(std::lround(m_resizeOriginSize.width()));
    const int origH = static_cast<int>(std::lround(m_resizeOriginSize.height()));
    if (m_resizePreviewSize.width() == origW && m_resizePreviewSize.height() == origH) {
        return;
    }

    const QTextBlock block = m_noteDocument->findBlock(m_selectedImagePosition);
    if (!block.isValid()) {
        return;
    }

    QTextImageFormat updatedFormat;
    bool found = false;
    for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        if (!fragment.isValid()) {
            continue;
        }
        if (m_selectedImagePosition >= fragment.position() &&
            m_selectedImagePosition < fragment.position() + fragment.length() &&
            fragment.charFormat().isImageFormat()) {
            updatedFormat = fragment.charFormat().toImageFormat();
            found = true;
            break;
        }
    }
    if (!found) {
        return;
    }

    updatedFormat.setWidth(static_cast<qreal>(m_resizePreviewSize.width()));
    updatedFormat.setHeight(static_cast<qreal>(m_resizePreviewSize.height()));

    const QScopedValueRollback<bool> suppressGuard(m_suppressClearSelectionOnCursorChange, true);
    QTextCursor editCursor(m_noteDocument);
    editCursor.beginEditBlock();
    editCursor.setPosition(m_selectedImagePosition);
    editCursor.setPosition(m_selectedImagePosition + 1, QTextCursor::KeepAnchor);
    editCursor.setCharFormat(updatedFormat);
    editCursor.endEditBlock();

    // If the user enlarged an inline image beyond its display-scaled decoded bitmap, evict it
    // so viewport lazy-loading re-decodes at the sharper target size from the stored WebP BLOB.
    if (const std::optional<ImageId> id = NoteDocument::parseImageId(QUrl(updatedFormat.name()));
        id.has_value()) {
        const QSize cachedSize = m_noteDocument->decodedImageSize(*id);
        const qreal dpr = std::max<qreal>(1.0, devicePixelRatioF());
        const int neededW =
            std::max(1, static_cast<int>(std::ceil(m_resizePreviewSize.width() * dpr)));
        const int neededH =
            std::max(1, static_cast<int>(std::ceil(m_resizePreviewSize.height() * dpr)));
        if (cachedSize.isValid() &&
            (cachedSize.width() < neededW || cachedSize.height() < neededH)) {
            m_noteDocument->evictDecodedImage(*id);
            m_requestedImageIds.remove(*id);
            triggerVisibleImagesLoad();
        }
    }
}

void NoteEditor::appendImageContextMenuActions(QMenu* menu, const QPoint& pos) {
    if (menu == nullptr) {
        return;
    }

    std::optional<InlineImageHit> hit;
    if (!pos.isNull()) {
        hit = hitTestInlineImage(QPointF(pos));
    } else if (m_selectedImagePosition >= 0) {
        hit = inlineImageAtPosition(m_selectedImagePosition);
    }

    if (!hit.has_value()) {
        return;
    }

    m_selectedImagePosition = hit->docPosition;
    if (viewport() != nullptr) {
        viewport()->update();
    }

    menu->addSeparator();
    QAction* editAction = menu->addAction(QStringLiteral("Edit / Crop Image..."));
    QAction* zoomAction = menu->addAction(QStringLiteral("View Image (Zoom)..."));
    const int docPos = hit->docPosition;
    const ImageId imgId = hit->imageId;
    if (imgId > 0) {
        connect(editAction, &QAction::triggered, this,
                [this, docPos, imgId]() { emit imageEditRequested(docPos, imgId); });
        connect(zoomAction, &QAction::triggered, this,
                [this, docPos, imgId]() { emit imageZoomRequested(docPos, imgId); });
    } else {
        editAction->setEnabled(false);
        zoomAction->setEnabled(false);
    }
}

void NoteEditor::mousePressEvent(QMouseEvent* event) {
    if (event != nullptr && event->button() == Qt::LeftButton) {
        const QPointF pos = event->position();

        if (m_selectedImagePosition >= 0) {
            const std::optional<InlineImageHit> selectedHit =
                inlineImageAtPosition(m_selectedImagePosition);
            if (selectedHit.has_value()) {
                const ResizeHandle handle = hitTestResizeHandle(selectedHit->viewportRect, pos);
                if (handle != ResizeHandle::None) {
                    m_resizingImage = true;
                    m_activeResizeHandle = handle;
                    m_resizeOriginRect = selectedHit->viewportRect;
                    m_resizeOriginSize = selectedHit->logicalSize;
                    m_resizePreviewRect = selectedHit->viewportRect;
                    m_resizePreviewSize =
                        QSize(static_cast<int>(std::lround(selectedHit->logicalSize.width())),
                              static_cast<int>(std::lround(selectedHit->logicalSize.height())));
                    if (viewport() != nullptr) {
                        viewport()->setCursor(
                            (handle == ResizeHandle::TopLeft || handle == ResizeHandle::BottomRight)
                                ? Qt::SizeFDiagCursor
                                : Qt::SizeBDiagCursor);
                        m_hasResizeHoverCursor = true;
                        viewport()->update();
                    }
                    event->accept();
                    return;
                }
            } else {
                clearImageSelection();
            }
        }

        if (const std::optional<InlineImageHit> hit = hitTestInlineImage(pos); hit.has_value()) {
            m_selectedImagePosition = hit->docPosition;
            {
                const QScopedValueRollback<bool> guard(m_suppressClearSelectionOnCursorChange,
                                                       true);
                QTextCursor cursor = textCursor();
                cursor.setPosition(hit->docPosition + 1);
                setTextCursor(cursor);
            }
            if (viewport() != nullptr) {
                viewport()->update();
            }
            event->accept();
            return;
        }

        clearImageSelection();

        if (const std::optional<int> eolPos = endOfLinePositionForEmptyClick(pos);
            eolPos.has_value()) {
            if (!hasFocus()) {
                setFocus(Qt::MouseFocusReason);
            }
            QTextCursor cursor = textCursor();
            const QTextCursor::MoveMode moveMode = event->modifiers().testFlag(Qt::ShiftModifier)
                                                       ? QTextCursor::KeepAnchor
                                                       : QTextCursor::MoveAnchor;
            cursor.setPosition(*eolPos, moveMode);
            setTextCursor(cursor);
            event->accept();
            return;
        }
    }

    QTextEdit::mousePressEvent(event);
}

std::optional<int> NoteEditor::endOfLinePositionForEmptyClick(const QPointF& viewportPos) const {
    if (document() == nullptr) {
        return std::nullopt;
    }

    QAbstractTextDocumentLayout* layout = document()->documentLayout();
    if (layout == nullptr) {
        return std::nullopt;
    }
    (void)layout->documentSize();

    const qreal scrollX = (horizontalScrollBar() != nullptr)
                              ? static_cast<qreal>(horizontalScrollBar()->value())
                              : 0.0;
    const qreal scrollY =
        (verticalScrollBar() != nullptr) ? static_cast<qreal>(verticalScrollBar()->value()) : 0.0;
    const qreal docX = viewportPos.x() + scrollX;
    const qreal docY = viewportPos.y() + scrollY;

    for (QTextBlock block = document()->begin(); block.isValid(); block = block.next()) {
        const QRectF blockRect = layout->blockBoundingRect(block);
        if (docY < blockRect.top()) {
            break;
        }
        if (docY > blockRect.bottom()) {
            continue;
        }

        const QTextLayout* blockLayout = block.layout();
        if (blockLayout == nullptr || blockLayout->lineCount() <= 0) {
            return std::nullopt;
        }

        for (int lineIdx = 0; lineIdx < blockLayout->lineCount(); ++lineIdx) {
            const QTextLine line = blockLayout->lineAt(lineIdx);
            if (!line.isValid()) {
                continue;
            }
            const qreal lineTop = blockRect.top() + line.y();
            const qreal lineBottom = lineTop + line.height();
            if (docY < lineTop || docY > lineBottom) {
                continue;
            }

            const qreal lineEndX = blockRect.left() + line.naturalTextRect().right();
            if (docX > lineEndX) {
                if (lineIdx == blockLayout->lineCount() - 1) {
                    return block.position() + std::max(0, block.length() - 1);
                }
                return block.position() + line.xToCursor(line.naturalTextRect().right() + 10.0,
                                                         QTextLine::CursorOnCharacter);
            }
            return std::nullopt;
        }
        return std::nullopt;
    }

    return std::nullopt;
}

void NoteEditor::mouseMoveEvent(QMouseEvent* event) {
    if (event != nullptr && m_resizingImage) {
        updateResizePreview(event->position());
        if (viewport() != nullptr) {
            viewport()->update();
        }
        event->accept();
        return;
    }

    if (event != nullptr) {
        updateResizeHoverCursor(event->position());
    }

    QTextEdit::mouseMoveEvent(event);
}

void NoteEditor::mouseReleaseEvent(QMouseEvent* event) {
    if (event != nullptr && m_resizingImage && event->button() == Qt::LeftButton) {
        updateResizePreview(event->position());
        commitImageResize();
        m_resizingImage = false;
        m_activeResizeHandle = ResizeHandle::None;
        if (viewport() != nullptr) {
            viewport()->setCursor(Qt::IBeamCursor);
            m_hasResizeHoverCursor = false;
            viewport()->update();
        }
        event->accept();
        return;
    }

    QTextEdit::mouseReleaseEvent(event);
}

void NoteEditor::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event != nullptr && event->button() == Qt::LeftButton) {
        if (const std::optional<InlineImageHit> hit = hitTestInlineImage(event->position());
            hit.has_value()) {
            m_selectedImagePosition = hit->docPosition;
            if (viewport() != nullptr) {
                viewport()->update();
            }
            if (hit->imageId > 0) {
                emit imageZoomRequested(hit->docPosition, hit->imageId);
            }
            event->accept();
            return;
        }
    }

    QTextEdit::mouseDoubleClickEvent(event);
}

void NoteEditor::paintEvent(QPaintEvent* event) {
    QTextEdit::paintEvent(event);

    if (m_selectedImagePosition < 0 || viewport() == nullptr) {
        return;
    }

    QRectF targetRect;
    if (m_resizingImage) {
        targetRect = m_resizePreviewRect;
    } else {
        const std::optional<InlineImageHit> hit = inlineImageAtPosition(m_selectedImagePosition);
        if (!hit.has_value()) {
            m_selectedImagePosition = -1;
            return;
        }
        targetRect = hit->viewportRect;
    }

    if (!targetRect.isValid()) {
        return;
    }

    QPainter painter(viewport());
    painter.setRenderHint(QPainter::Antialiasing, false);

    const QColor accentColor(0x4D, 0xA6, 0xFF);
    QPen borderPen(accentColor, 2.0, m_resizingImage ? Qt::DashLine : Qt::SolidLine);
    borderPen.setCosmetic(true);
    painter.setPen(borderPen);
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(targetRect.adjusted(0.5, 0.5, -0.5, -0.5));

    // Crisp non-animated corner resize handles (ADR 0005).
    const std::array<QPointF, 4> corners = {
        targetRect.topLeft(),
        targetRect.topRight(),
        targetRect.bottomLeft(),
        targetRect.bottomRight(),
    };
    QPen handlePen(accentColor, 1.0);
    handlePen.setCosmetic(true);
    painter.setPen(handlePen);
    painter.setBrush(Qt::white);
    for (const QPointF& corner : corners) {
        painter.drawRect(centeredSquare(corner, kResizeHandleSizePx));
    }

    if (m_resizingImage && m_resizePreviewSize.isValid()) {
        const QString badgeText = QStringLiteral("%1 x %2")
                                      .arg(m_resizePreviewSize.width())
                                      .arg(m_resizePreviewSize.height());
        QFont badgeFont = font();
        badgeFont.setPointSize(9);
        painter.setFont(badgeFont);
        const QFontMetrics metrics(badgeFont);
        const QRect textRect = metrics.boundingRect(badgeText);
        const QRectF badgeRect(targetRect.left() + 6.0, targetRect.top() + 6.0,
                               static_cast<qreal>(textRect.width() + 10),
                               static_cast<qreal>(textRect.height() + 4));
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, 210));
        painter.drawRect(badgeRect);
        painter.setPen(Qt::white);
        painter.drawText(badgeRect, Qt::AlignCenter, badgeText);
    }
}

} // namespace ste
