#include "ui/NoteEditor.h"

#include "ui/NoteDocument.h"
#include "utils/HtmlSanitizer.h"

#include <QColor>
#include <QContextMenuEvent>
#include <QFont>
#include <QKeySequence>
#include <QMimeData>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPalette>
#include <QShortcut>
#include <QTextBlock>
#include <QTextCursor>

#include <algorithm>
#include <utility>

namespace ste {

NoteEditor::NoteEditor(QWidget* parent) : QTextEdit(parent) {
    FontRegistry::ensureInitialized();

    setObjectName(QStringLiteral("noteEditor"));
    setFrameShape(QFrame::NoFrame);
    setAcceptRichText(false);
    setUndoRedoEnabled(true);

    // Pure-black background (#000000) with high-contrast text (FR-04).
    QPalette darkPalette = palette();
    darkPalette.setColor(QPalette::Window, QColor(Qt::black));
    darkPalette.setColor(QPalette::Base, QColor(Qt::black));
    darkPalette.setColor(QPalette::WindowText, QColor(Qt::white));
    darkPalette.setColor(QPalette::Text, QColor(Qt::white));
    darkPalette.setColor(QPalette::Highlight, QColor(0x22, 0x22, 0x22));
    darkPalette.setColor(QPalette::HighlightedText, QColor(Qt::white));
    setPalette(darkPalette);
    setAutoFillBackground(true);
    if (viewport() != nullptr) {
        viewport()->setPalette(darkPalette);
        viewport()->setAutoFillBackground(true);
    }

    setStyleSheet(QStringLiteral("QTextEdit#noteEditor {"
                                 "  background-color: #000000;"
                                 "  color: #FFFFFF;"
                                 "  border: none;"
                                 "  selection-background-color: #222222;"
                                 "  selection-color: #FFFFFF;"
                                 "}"));

    m_noteDocument = new NoteDocument(this);
    setDocument(m_noteDocument);

    applyScaledFont();

    // Ensure Ctrl+Y always triggers document-scoped Redo alongside Ctrl+Z Undo (FR-13),
    // independent of platform QKeySequence::Redo mappings.
    m_redoShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Y), this, nullptr, nullptr,
                                   Qt::WidgetWithChildrenShortcut);
    connect(m_redoShortcut, &QShortcut::activated, this, &QTextEdit::redo);
}

NoteDocument* NoteEditor::noteDocument() const noexcept {
    return m_noteDocument;
}

int NoteEditor::zoomPercent() const noexcept {
    return m_zoomPercent;
}

void NoteEditor::setZoomPercent(int percent) {
    const int clamped = std::clamp(percent, kMinZoomPercent, kMaxZoomPercent);
    if (clamped == m_zoomPercent) {
        return;
    }
    m_zoomPercent = clamped;
    applyScaledFont();
    emit zoomPercentChanged(m_zoomPercent);
}

void NoteEditor::zoomInStep() {
    setZoomPercent(m_zoomPercent + kZoomStepPercent);
}

void NoteEditor::zoomOutStep() {
    setZoomPercent(m_zoomPercent - kZoomStepPercent);
}

void NoteEditor::resetZoom() {
    setZoomPercent(kDefaultZoomPercent);
}

void NoteEditor::setCuratedFontCategory(FontCategory category) {
    m_defaultFontCategory = category;
    applyScaledFont();
}

void NoteEditor::setPromptForRichPasteEnabled(bool enabled) noexcept {
    m_promptForRichPasteEnabled = enabled;
}

bool NoteEditor::promptForRichPasteEnabled() const noexcept {
    return m_promptForRichPasteEnabled;
}

void NoteEditor::setRichPasteConfirmCallback(std::function<bool()> callback) {
    m_richPasteConfirmCallback = std::move(callback);
}

void NoteEditor::jumpToBlock(int blockNumber) {
    if (blockNumber < 0 || document() == nullptr) {
        return;
    }
    const QTextBlock block = document()->findBlockByNumber(blockNumber);
    if (!block.isValid()) {
        return;
    }
    QTextCursor cursor(block);
    setTextCursor(cursor);
    ensureCursorVisible();
}

void NoteEditor::triggerVisibleImagesLoad() {
    // Implemented in M3.3 (viewport-based lazy loading).
}

void NoteEditor::insertFromMimeData(const QMimeData* source) {
    if (source == nullptr) {
        return;
    }

    // Default to safe plain-text-only paste (FR-15); only insert sanitized HTML when
    // prompting is enabled and explicitly confirmed (FR-15, NFR-18).
    if (m_promptForRichPasteEnabled && source->hasHtml() && m_richPasteConfirmCallback &&
        m_richPasteConfirmCallback()) {
        const QString sanitizedHtml = HtmlSanitizer::sanitize(source->html());
        if (!sanitizedHtml.isEmpty()) {
            textCursor().insertHtml(sanitizedHtml);
            return;
        }
    }

    if (source->hasText()) {
        insertPlainText(source->text());
    }
}

void NoteEditor::mousePressEvent(QMouseEvent* event) {
    QTextEdit::mousePressEvent(event);
}

void NoteEditor::mouseMoveEvent(QMouseEvent* event) {
    QTextEdit::mouseMoveEvent(event);
}

void NoteEditor::mouseReleaseEvent(QMouseEvent* event) {
    QTextEdit::mouseReleaseEvent(event);
}

void NoteEditor::paintEvent(QPaintEvent* event) {
    QTextEdit::paintEvent(event);
}

void NoteEditor::contextMenuEvent(QContextMenuEvent* event) {
    QTextEdit::contextMenuEvent(event);
}

void NoteEditor::applyScaledFont() {
    QFont font = FontRegistry::createFont(m_defaultFontCategory, kDefaultFontPointSize);
    const qreal scaledPointSize = m_baseFontPointSize * (static_cast<qreal>(m_zoomPercent) / 100.0);
    font.setPointSizeF(scaledPointSize);

    setFont(font);
    if (m_noteDocument != nullptr) {
        const bool wasModified = m_noteDocument->isModified();
        m_noteDocument->setDefaultFont(font);
        m_noteDocument->setModified(wasModified);
    }
}

} // namespace ste
