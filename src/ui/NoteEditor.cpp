#include "ui/NoteEditor.h"

#include "ui/NoteDocument.h"
#include "utils/HtmlSanitizer.h"

#include <QColor>
#include <QContextMenuEvent>
#include <QKeySequence>
#include <QMimeData>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPalette>
#include <QScopedValueRollback>
#include <QShortcut>
#include <QString>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>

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

    m_defaultDocument = new NoteDocument(this);
    setActiveNoteDocument(m_defaultDocument);

    // Ensure Ctrl+Y always triggers document-scoped Redo alongside Ctrl+Z Undo (FR-13),
    // independent of platform QKeySequence::Redo mappings.
    m_redoShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Y), this, nullptr, nullptr,
                                   Qt::WidgetWithChildrenShortcut);
    connect(m_redoShortcut, &QShortcut::activated, this, &QTextEdit::redo);

    connect(this, &QTextEdit::cursorPositionChanged, this, &NoteEditor::emitFormatStateChanged);
    connect(this, &QTextEdit::selectionChanged, this, &NoteEditor::emitFormatStateChanged);
    connect(this, &QTextEdit::currentCharFormatChanged, this,
            [this](const QTextCharFormat&) { emitFormatStateChanged(); });
    connect(this, &QTextEdit::undoAvailable, this, [this](bool) { emitFormatStateChanged(); });
    connect(this, &QTextEdit::redoAvailable, this, [this](bool) { emitFormatStateChanged(); });
}

NoteDocument* NoteEditor::noteDocument() const noexcept {
    return m_noteDocument;
}

void NoteEditor::setActiveNoteDocument(NoteDocument* doc) {
    NoteDocument* target = (doc != nullptr) ? doc : m_defaultDocument;
    if (m_noteDocument == target && document() == target) {
        return;
    }

    if (m_docContentsChangedConn) {
        QObject::disconnect(m_docContentsChangedConn);
    }

    m_noteDocument = target;
    {
        const QScopedValueRollback<bool> guard(m_internalFormatUpdate, true);
        setDocument(m_noteDocument);
        const int docZoom = m_noteDocument->appliedZoomPercent();
        applyScaledFont();
        if (docZoom != m_zoomPercent) {
            rescaleDocumentFontSizes(docZoom, m_zoomPercent);
        }
    }

    m_docContentsChangedConn = connect(m_noteDocument, &QTextDocument::contentsChanged, this,
                                       &NoteEditor::activeDocumentContentsChanged);
    emitFormatStateChanged();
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

void NoteEditor::emitFormatStateChanged() {
    emit formatStateChanged(currentFormatState());
}

} // namespace ste
