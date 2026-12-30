#include "ui/NoteDocument.h"
#include "ui/NoteEditor.h"

#include <QAbstractTextDocumentLayout>
#include <QRectF>
#include <QResizeEvent>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextFragment>
#include <QTextImageFormat>
#include <QTextLayout>
#include <QTextLine>
#include <QUrl>

#include <optional>
#include <vector>

namespace ste {

namespace {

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

} // namespace ste
