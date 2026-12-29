#pragma once

#include "utils/FontRegistry.h"

#include <QColor>
#include <QMetaObject>
#include <QTextEdit>
#include <Qt>

#include <functional>

class QContextMenuEvent;
class QMimeData;
class QMouseEvent;
class QPaintEvent;
class QShortcut;
class QTextCharFormat;

namespace ste {

class NoteDocument;

enum class EditorListStyle {
    None,
    Bullet,
    Arrow,
    Numbered,
};

struct EditorFormatState {
    FontCategory fontCategory = FontCategory::SansSerif;
    int fontPointSize = kDefaultFontPointSize;
    int headingLevel = 0; // 0 = Normal, 1 = H1, 2 = H2, 3 = H3.
    bool bold = false;
    bool italic = false;
    bool underline = false;
    QColor textColor = Qt::white;
    QColor highlightColor; // Invalid when no highlight/background is applied.
    Qt::Alignment alignment = Qt::AlignLeft;
    int indent = 0;
    EditorListStyle listStyle = EditorListStyle::None;
    int zoomPercent = kDefaultZoomPercent;
    bool canUndo = false;
    bool canRedo = false;
    bool hasSelection = false;
};

class NoteEditor : public QTextEdit {
    Q_OBJECT

public:
    explicit NoteEditor(QWidget* parent = nullptr);

    NoteDocument* noteDocument() const noexcept;
    void setActiveNoteDocument(NoteDocument* doc);
    void loadLogicalHtml(const QString& html);
    QString toLogicalHtml() const;
    bool isInternalFormatUpdate() const noexcept { return m_internalFormatUpdate; }

    int zoomPercent() const noexcept;
    void setZoomPercent(int percent); // Clamped to 50..200 (default 100, step 10).
    void zoomInStep();
    void zoomOutStep();
    void resetZoom();

    void setCuratedFontCategory(FontCategory category);

    // Essential formatting APIs (FR-13).
    void applyFontCategory(FontCategory category);
    void applyFontPointSize(int pointSize);
    void applyHeadingLevel(int level); // 0 = Normal, 1..3 = H1..H3.

    void toggleBold();
    void toggleItalic();
    void toggleUnderline();
    void setTextColorValue(const QColor& color);
    void setHighlightColorValue(const QColor& color);
    void toggleSelectionCase();

    void setParagraphAlignment(Qt::Alignment alignment);
    void increaseIndent();
    void decreaseIndent();

    void setListStyle(EditorListStyle style);
    void toggleListStyle(EditorListStyle style);

    EditorFormatState currentFormatState() const;

    void setPromptForRichPasteEnabled(bool enabled) noexcept;
    bool promptForRichPasteEnabled() const noexcept;
    // Optional confirmation callback invoked when promptForRichPasteEnabled() is true
    // and pasted MIME data contains HTML. If unset, paste falls back to plain text.
    void setRichPasteConfirmCallback(std::function<bool()> callback);
    void jumpToBlock(int blockNumber);
    void triggerVisibleImagesLoad();

signals:
    void zoomPercentChanged(int percent);
    void formatStateChanged(const ste::EditorFormatState& state);
    void activeDocumentContentsChanged();

protected:
    void insertFromMimeData(const QMimeData* source) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    void applyScaledFont();
    void rescaleDocumentFontSizes(int fromZoomPercent, int toZoomPercent);
    void applyCharFormat(const QTextCharFormat& format);
    void emitFormatStateChanged();
    int logicalPointSizeForFormat(const QTextCharFormat& format) const;
    FontCategory fontCategoryForFormat(const QTextCharFormat& format) const;

    NoteDocument* m_defaultDocument = nullptr;
    NoteDocument* m_noteDocument = nullptr;
    QMetaObject::Connection m_docContentsChangedConn;
    QShortcut* m_redoShortcut = nullptr;
    FontCategory m_defaultFontCategory = FontCategory::SansSerif;
    qreal m_baseFontPointSize = static_cast<qreal>(kDefaultFontPointSize);
    int m_zoomPercent = kDefaultZoomPercent;
    bool m_internalFormatUpdate = false;
    bool m_promptForRichPasteEnabled = false;
    std::function<bool()> m_richPasteConfirmCallback;
};

} // namespace ste
