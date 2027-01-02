#pragma once

#include "utils/FontRegistry.h"
#include "utils/Types.h"

#include <QColor>
#include <QImage>
#include <QMetaObject>
#include <QPoint>
#include <QPointF>
#include <QRectF>
#include <QSet>
#include <QSize>
#include <QSizeF>
#include <QTextEdit>
#include <Qt>

#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

class QContextMenuEvent;
class QKeyEvent;
class QMenu;
class QMimeData;
class QMouseEvent;
class QPaintEvent;
class QResizeEvent;
class QShortcut;
class QTextCharFormat;
class QTimer;
class QWheelEvent;

namespace ste {

class NoteDocument;
class SpellChecker;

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

    void setPasteMode(PasteMode mode) noexcept;
    PasteMode pasteMode() const noexcept;
    void setPasteNoticeShown(bool shown) noexcept;
    bool pasteNoticeShown() const noexcept;
    void setFirstPasteNoticeCallback(std::function<void()> callback);
    void setPromptForRichPasteEnabled(bool enabled) noexcept;
    bool promptForRichPasteEnabled() const noexcept;
    // Optional confirmation callback invoked when pasteMode() is PasteMode::Prompt
    // and pasted MIME data contains HTML. If unset, paste falls back to plain text.
    void setRichPasteConfirmCallback(std::function<bool()> callback);
    void setImageFilePickerCallback(std::function<QString()> callback);
    std::unique_ptr<QMenu> createEditorContextMenu(const QPoint& pos = QPoint{});

    // Inline image insertion (FR-21, NFR-11): renders immediately from RAM under
    // db://img/pending_<token> and emits imageInsertRequested(). Returns tempToken (0 on failure).
    int insertInlineImage(const QImage& image);
    int replaceInlineImage(int docPosition, const QImage& image);
    bool resolvePendingImage(int tempToken, ImageId finalId, int width, int height);
    static bool resolvePendingImageInDocument(NoteDocument* doc, int tempToken, ImageId finalId,
                                              int width, int height,
                                              bool retainDecodedInCache = true);
    std::size_t transientImageCacheBytes() const noexcept;

    void jumpToBlock(int blockNumber);
    void triggerVisibleImagesLoad();
    void resetPendingImageLoadRequests();
    void applyDecodedImage(ImageId id, const QImage& image);
    void markImageLoadFailed(ImageId id);
    QSet<ImageId> visibleImageIds() const;

    // Inline image selection & interactive resizing (FR-22).
    bool hasSelectedImage() const noexcept;
    int selectedImagePosition() const noexcept;
    QRectF selectedImageViewportRect() const;
    void clearImageSelection();

    // In-document search highlighting and navigation via ExtraSelection (FR-20).
    int setSearchQuery(const QString& query);
    bool setCurrentSearchMatchIndex(int index);
    bool nextSearchMatch();
    bool previousSearchMatch();
    void clearSearchHighlights();
    int currentSearchMatchIndex() const noexcept { return m_currentSearchMatchIndex; }
    int searchMatchCount() const noexcept { return static_cast<int>(m_searchMatches.size()); }

    // On-demand spell checking via libhunspell QSyntaxHighlighter (FR-19, NFR-20).
    void setSpellCheckEnabled(bool enabled);
    bool isSpellCheckEnabled() const noexcept;
    SpellChecker* spellChecker() const noexcept { return m_spellChecker; }

signals:
    void zoomPercentChanged(int percent);
    void formatStateChanged(const ste::EditorFormatState& state);
    void activeDocumentContentsChanged();
    void imageInsertRequested(int tempToken, const QImage& image);
    void imageLoadRequested(ste::ImageId id);
    void imageEditRequested(int docPosition, ste::ImageId id);
    void imageZoomRequested(int docPosition, ste::ImageId id);
    void searchMatchFocusChanged(int matchIndex);

protected:
    bool canInsertFromMimeData(const QMimeData* source) const override;
    void insertFromMimeData(const QMimeData* source) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    enum class ResizeHandle {
        None,
        TopLeft,
        TopRight,
        BottomLeft,
        BottomRight,
    };

    struct InlineImageHit {
        int docPosition = -1;
        ImageId imageId = 0;
        QRectF viewportRect;
        QSizeF logicalSize;
    };

    void applyScaledFont();
    void rescaleDocumentFontSizes(int fromZoomPercent, int toZoomPercent);
    void applyCharFormat(const QTextCharFormat& format);
    void emitFormatStateChanged();
    struct PendingHtmlImage {
        int token = 0;
        QImage image;
    };
    QString ingestHtmlEmbeddedImages(const QString& rawHtml,
                                     std::vector<PendingHtmlImage>& pendingOut);
    bool insertSanitizedHtml(const QString& rawHtml);
    void normalizePastedBlocks(QTextCursor& editCursor, int startBlockNum, int endBlockNum);
    std::optional<int> endOfLinePositionForEmptyClick(const QPointF& viewportPos) const;
    void triggerInsertImageFromFile();
    void clearClipboardImageCache();
    void clearNormalizedImageCache();
    std::optional<InlineImageHit> hitTestInlineImage(const QPointF& viewportPos) const;
    std::optional<InlineImageHit> inlineImageAtPosition(int docPosition) const;
    ResizeHandle hitTestResizeHandle(const QRectF& imageRect, const QPointF& viewportPos) const;
    void updateResizeHoverCursor(const QPointF& viewportPos);
    void updateResizePreview(const QPointF& viewportPos);
    void commitImageResize();
    void appendImageContextMenuActions(QMenu* menu, const QPoint& pos);
    void applySearchExtraSelections();
    void scrollToCurrentSearchMatch();
    static QImage normalizeInlineImage(const QImage& image);
    int logicalPointSizeForFormat(const QTextCharFormat& format) const;
    FontCategory fontCategoryForFormat(const QTextCharFormat& format) const;

    NoteDocument* m_defaultDocument = nullptr;
    NoteDocument* m_noteDocument = nullptr;
    SpellChecker* m_spellChecker = nullptr;
    QMetaObject::Connection m_docContentsChangedConn;
    QMetaObject::Connection m_docLayoutSizeChangedConn;
    QShortcut* m_redoShortcut = nullptr;
    QShortcut* m_boldShortcut = nullptr;
    QShortcut* m_italicShortcut = nullptr;
    QShortcut* m_underlineShortcut = nullptr;
    std::vector<QShortcut*> m_zoomShortcuts;
    FontCategory m_defaultFontCategory = FontCategory::SansSerif;
    qreal m_baseFontPointSize = static_cast<qreal>(kDefaultFontPointSize);
    int m_zoomPercent = kDefaultZoomPercent;
    int m_wheelZoomDelta = 0;
    bool m_internalFormatUpdate = false;
    bool m_updatingVisibleImages = false;
    PasteMode m_pasteMode = PasteMode::PlainText;
    bool m_pasteNoticeShown = false;
    bool m_promptForRichPasteEnabled = false;
    int m_nextPendingImageToken = 1;
    QImage m_cachedClipboardImage;
    qint64 m_lastNormalizedSourceKey = 0;
    QImage m_lastNormalizedImage;
    QTimer* m_clipboardCacheTimer = nullptr;
    QTimer* m_normalizedCacheTimer = nullptr;
    QSet<ImageId> m_requestedImageIds;
    int m_selectedImagePosition = -1;
    ResizeHandle m_activeResizeHandle = ResizeHandle::None;
    bool m_resizingImage = false;
    bool m_suppressClearSelectionOnCursorChange = false;
    bool m_hasResizeHoverCursor = false;
    QRectF m_resizeOriginRect;
    QSizeF m_resizeOriginSize;
    QRectF m_resizePreviewRect;
    QSize m_resizePreviewSize;
    QString m_searchQuery;
    std::vector<std::pair<int, int>> m_searchMatches;
    int m_currentSearchMatchIndex = -1;
    bool m_navigatingSearchMatch = false;
    std::function<void()> m_firstPasteNoticeCallback;
    std::function<bool()> m_richPasteConfirmCallback;
    std::function<QString()> m_imageFilePickerCallback;
};

} // namespace ste
