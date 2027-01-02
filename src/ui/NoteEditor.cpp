#include "ui/NoteEditor.h"

#include "services/ImagePipeline.h"
#include "services/SpellChecker.h"
#include "ui/NoteDocument.h"
#include "ui/NoteEditor_Internal.h"
#include "utils/HtmlSanitizer.h"

#include <QAbstractTextDocumentLayout>
#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QByteArray>
#include <QClipboard>
#include <QColor>
#include <QContextMenuEvent>
#include <QFileDialog>
#include <QImageReader>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMenu>
#include <QMimeData>
#include <QPalette>
#include <QPixmap>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QSet>
#include <QShortcut>
#include <QString>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFragment>
#include <QTextImageFormat>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace ste {

namespace {

constexpr int kMaxInlineImageWidthPx = 960;
constexpr int kMaxInlineImageHeightPx = 540;
constexpr qsizetype kMaxEmbeddedImageBase64Bytes = 16LL * 1024LL * 1024LL;
constexpr int kClipboardImageCacheTtlMs = 500;
constexpr qsizetype kMaxTransientImageCacheBytes = 2560LL * 1024LL;
constexpr int kPasteHeading1PointSize = 20;
constexpr int kPasteHeading2PointSize = 16;
constexpr int kPasteHeading3PointSize = 13;
const QColor kSearchInactiveBg(0x5A, 0x45, 0x00);
const QColor kSearchInactiveFg(Qt::white);
const QColor kSearchActiveBg(0xD9, 0x77, 0x06);
const QColor kSearchActiveFg(Qt::black);

int pastedHeadingPointSize(int level) noexcept {
    switch (level) {
    case 1:
        return kPasteHeading1PointSize;
    case 2:
        return kPasteHeading2PointSize;
    case 3:
        return kPasteHeading3PointSize;
    default:
        return kDefaultFontPointSize;
    }
}

QString decodeBasicHtmlEntities(const QString& input) {
    QString out;
    out.reserve(input.size());
    const qsizetype len = input.size();
    qsizetype i = 0;
    while (i < len) {
        if (input[i] != QLatin1Char('&')) {
            out += input[i++];
            continue;
        }
        const qsizetype semi = input.indexOf(QLatin1Char(';'), i + 1);
        if (semi == -1 || semi - i > 12) {
            out += input[i++];
            continue;
        }
        const QStringView entity = QStringView(input).sliced(i + 1, semi - i - 1);
        if (entity == QLatin1StringView("amp")) {
            out += QLatin1Char('&');
        } else if (entity == QLatin1StringView("lt")) {
            out += QLatin1Char('<');
        } else if (entity == QLatin1StringView("gt")) {
            out += QLatin1Char('>');
        } else if (entity == QLatin1StringView("quot")) {
            out += QLatin1Char('"');
        } else if (entity == QLatin1StringView("apos")) {
            out += QLatin1Char('\'');
        } else if (entity == QLatin1StringView("nbsp")) {
            out += QChar(0x00A0);
        } else if (entity.startsWith(QLatin1Char('#'))) {
            bool ok = false;
            uint codePoint = 0;
            if (entity.size() > 2 &&
                (entity[1] == QLatin1Char('x') || entity[1] == QLatin1Char('X'))) {
                codePoint = entity.sliced(2).toUInt(&ok, 16);
            } else {
                codePoint = entity.sliced(1).toUInt(&ok, 10);
            }
            if (ok && codePoint > 0 && codePoint <= 0x10FFFFu &&
                !(codePoint >= 0xD800u && codePoint <= 0xDFFFu)) {
                out += QString::fromUcs4(reinterpret_cast<const char32_t*>(&codePoint), 1);
            } else {
                out += QStringView(input).sliced(i, semi - i + 1);
            }
        } else {
            out += QStringView(input).sliced(i, semi - i + 1);
        }
        i = semi + 1;
    }
    return out;
}

QString escapeHtmlAttrValue(const QString& value) {
    QString out;
    out.reserve(value.size());
    for (const QChar ch : value) {
        switch (ch.unicode()) {
        case '&':
            out += QLatin1StringView("&amp;");
            break;
        case '<':
            out += QLatin1StringView("&lt;");
            break;
        case '>':
            out += QLatin1StringView("&gt;");
            break;
        case '"':
            out += QLatin1StringView("&quot;");
            break;
        default:
            out += ch;
            break;
        }
    }
    return out;
}

bool htmlHasVisibleText(const QString& html) {
    if (html.isEmpty()) {
        return false;
    }

    QString stripped = html;
    static const QRegularExpression kCommentRegex(QStringLiteral(R"(<!--[\s\S]*?-->)"));
    static const QRegularExpression kRawTextRegex(
        QStringLiteral(R"(<(script|style)\b[^>]*>[\s\S]*?</\1\s*>)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kTagRegex(QStringLiteral(R"(<[^>]*>)"));

    stripped.remove(kCommentRegex);
    stripped.remove(kRawTextRegex);
    stripped.remove(kTagRegex);
    stripped = decodeBasicHtmlEntities(stripped);

    for (const QChar ch : stripped) {
        if (!ch.isSpace() && ch != QChar(0x00A0) && ch != QChar::ObjectReplacementCharacter) {
            return true;
        }
    }
    return false;
}

QImage decodeDataImageUri(const QString& uri) {
    const QString trimmed = uri.trimmed();
    if (!trimmed.startsWith(QLatin1StringView("data:image/"), Qt::CaseInsensitive)) {
        return {};
    }
    const qsizetype commaIdx = trimmed.indexOf(QLatin1Char(','));
    if (commaIdx <= 11) {
        return {};
    }

    const QString header = trimmed.sliced(5, commaIdx - 5).toLower();
    if (!header.contains(QLatin1StringView(";base64"))) {
        return {};
    }
    const qsizetype semiIdx = header.indexOf(QLatin1Char(';'));
    const QString mimeSubtype = (semiIdx > 6) ? header.sliced(6, semiIdx - 6).trimmed() : QString{};
    if (mimeSubtype.isEmpty() || mimeSubtype.contains(QLatin1StringView("svg"))) {
        return {};
    }

    const QString payload = trimmed.sliced(commaIdx + 1);
    if (payload.isEmpty() || payload.size() > kMaxEmbeddedImageBase64Bytes) {
        return {};
    }

    const QByteArray rawBytes = QByteArray::fromBase64(payload.toLatin1());
    if (rawBytes.isEmpty()) {
        return {};
    }

    QBuffer buffer;
    buffer.setData(rawBytes);
    if (!buffer.open(QIODevice::ReadOnly)) {
        return {};
    }
    QImageReader reader(&buffer);
    reader.setAutoTransform(true);
    if (reader.format().isEmpty()) {
        return {};
    }
    return reader.read();
}

QString extractTagAttribute(const QString& tagBody, const QString& attrName) {
    static const QRegularExpression kAttrRegex(QStringLiteral(
        R"re(([a-zA-Z_:][a-zA-Z0-9_:\-]*)\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>"']+)))re"));
    QRegularExpressionMatchIterator it = kAttrRegex.globalMatch(tagBody);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        if (m.captured(1).compare(attrName, Qt::CaseInsensitive) == 0) {
            if (!m.captured(2).isNull()) {
                return m.captured(2);
            }
            if (!m.captured(3).isNull()) {
                return m.captured(3);
            }
            return m.captured(4);
        }
    }
    return {};
}

QImage loadLocalImageFile(const QString& filePath) {
    if (filePath.isEmpty()) {
        return {};
    }
    QImageReader reader(filePath);
    reader.setAutoTransform(true);
    return reader.read();
}

bool hasLocalImageFileUrl(const QMimeData* source) {
    if (source == nullptr || !source->hasUrls()) {
        return false;
    }
    const QList<QUrl> urls = source->urls();
    for (const QUrl& url : urls) {
        if (!url.isLocalFile()) {
            continue;
        }
        const QString localPath = url.toLocalFile();
        if (!localPath.isEmpty() && !QImageReader::imageFormat(localPath).isEmpty()) {
            return true;
        }
    }
    return false;
}

QSize computeInlineDisplaySize(const QSize& originalSize) {
    if (!originalSize.isValid() || originalSize.width() <= 0 || originalSize.height() <= 0) {
        return {};
    }
    if (originalSize.width() <= kMaxInlineImageWidthPx &&
        originalSize.height() <= kMaxInlineImageHeightPx) {
        return originalSize;
    }
    return originalSize.scaled(kMaxInlineImageWidthPx, kMaxInlineImageHeightPx,
                               Qt::KeepAspectRatio);
}

} // namespace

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
    darkPalette.setColor(QPalette::Highlight, QColor(0x48, 0x48, 0x48));
    darkPalette.setColor(QPalette::HighlightedText, QColor(Qt::white));
    setPalette(darkPalette);
    setAutoFillBackground(true);
    if (viewport() != nullptr) {
        viewport()->setPalette(darkPalette);
        viewport()->setAutoFillBackground(true);
        viewport()->setMouseTracking(true);
    }

    setStyleSheet(QStringLiteral("QTextEdit#noteEditor {"
                                 "  background-color: #000000;"
                                 "  color: #FFFFFF;"
                                 "  border: none;"
                                 "  selection-background-color: #484848;"
                                 "  selection-color: #FFFFFF;"
                                 "}"));

    m_defaultDocument = new NoteDocument(this);
    m_spellChecker = new SpellChecker(m_defaultDocument);
    setActiveNoteDocument(m_defaultDocument);

    // Ensure Ctrl+Y always triggers document-scoped Redo alongside Ctrl+Z Undo (FR-13),
    // independent of platform QKeySequence::Redo mappings.
    m_redoShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Y), this, nullptr, nullptr,
                                   Qt::WidgetWithChildrenShortcut);
    connect(m_redoShortcut, &QShortcut::activated, this, &QTextEdit::redo);

    // Character formatting shortcuts remain active even when the toolbar is hidden or wrapped.
    m_boldShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_B), this, nullptr, nullptr,
                                   Qt::WidgetWithChildrenShortcut);
    connect(m_boldShortcut, &QShortcut::activated, this, &NoteEditor::toggleBold);

    m_italicShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_I), this, nullptr, nullptr,
                                     Qt::WidgetWithChildrenShortcut);
    connect(m_italicShortcut, &QShortcut::activated, this, &NoteEditor::toggleItalic);

    m_underlineShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_U), this, nullptr, nullptr,
                                        Qt::WidgetWithChildrenShortcut);
    connect(m_underlineShortcut, &QShortcut::activated, this, &NoteEditor::toggleUnderline);

    // Zoom shortcuts (Ctrl++ / Ctrl+= / Ctrl+-) remain active even when the toolbar is hidden.
    QList<QKeySequence> registeredZoomSeqs;
    auto addZoomShortcut = [this, &registeredZoomSeqs](const QKeySequence& seq, auto slot) {
        if (seq.isEmpty() || registeredZoomSeqs.contains(seq)) {
            return;
        }
        registeredZoomSeqs.append(seq);
        auto* shortcut = new QShortcut(seq, this, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
        connect(shortcut, &QShortcut::activated, this, slot);
        m_zoomShortcuts.push_back(shortcut);
    };
    addZoomShortcut(QKeySequence::ZoomIn, &NoteEditor::zoomInStep);
    addZoomShortcut(QKeySequence(Qt::CTRL | Qt::Key_Plus), &NoteEditor::zoomInStep);
    addZoomShortcut(QKeySequence(Qt::CTRL | Qt::Key_Equal), &NoteEditor::zoomInStep);
    addZoomShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Equal), &NoteEditor::zoomInStep);
    addZoomShortcut(QKeySequence::ZoomOut, &NoteEditor::zoomOutStep);
    addZoomShortcut(QKeySequence(Qt::CTRL | Qt::Key_Minus), &NoteEditor::zoomOutStep);

    connect(this, &QTextEdit::cursorPositionChanged, this, [this]() {
        if (!m_suppressClearSelectionOnCursorChange && !m_resizingImage) {
            clearImageSelection();
        }
        if (!m_navigatingSearchMatch && !m_searchMatches.empty()) {
            const int cursorPos = textCursor().position();
            for (std::size_t i = 0; i < m_searchMatches.size(); ++i) {
                const auto [start, length] = m_searchMatches[i];
                if (cursorPos >= start && cursorPos <= start + length) {
                    const int matchIdx = static_cast<int>(i);
                    if (m_currentSearchMatchIndex != matchIdx) {
                        m_currentSearchMatchIndex = matchIdx;
                        applySearchExtraSelections();
                        emit searchMatchFocusChanged(m_currentSearchMatchIndex);
                    }
                    break;
                }
            }
        }
        emitFormatStateChanged();
    });
    connect(this, &QTextEdit::selectionChanged, this, &NoteEditor::emitFormatStateChanged);
    connect(this, &QTextEdit::currentCharFormatChanged, this,
            [this](const QTextCharFormat&) { emitFormatStateChanged(); });
    connect(this, &QTextEdit::undoAvailable, this, [this](bool) { emitFormatStateChanged(); });
    connect(this, &QTextEdit::redoAvailable, this, [this](bool) { emitFormatStateChanged(); });

    m_clipboardCacheTimer = new QTimer(this);
    m_clipboardCacheTimer->setSingleShot(true);
    m_clipboardCacheTimer->setInterval(kClipboardImageCacheTtlMs);
    connect(m_clipboardCacheTimer, &QTimer::timeout, this, &NoteEditor::clearClipboardImageCache);

    m_normalizedCacheTimer = new QTimer(this);
    m_normalizedCacheTimer->setSingleShot(true);
    m_normalizedCacheTimer->setInterval(0);
    connect(m_normalizedCacheTimer, &QTimer::timeout, this, &NoteEditor::clearNormalizedImageCache);

    if (QClipboard* clipboard = QApplication::clipboard(); clipboard != nullptr) {
        connect(clipboard, &QClipboard::dataChanged, this, &NoteEditor::clearClipboardImageCache);
    }

    if (QScrollBar* vbar = verticalScrollBar(); vbar != nullptr) {
        connect(vbar, &QScrollBar::valueChanged, this, [this](int) { triggerVisibleImagesLoad(); });
    }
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
    if (m_docLayoutSizeChangedConn) {
        QObject::disconnect(m_docLayoutSizeChangedConn);
    }

    // NFR-12: fully clear decoded image RAM cache and transient block layouts when switching away
    // from a node document (preserves text, formatting, and per-node Undo/Redo history for FR-13).
    if (m_noteDocument != nullptr && m_noteDocument != target) {
        m_noteDocument->clearImageCache();
        m_noteDocument->clearCachedLayouts();
    }
    clearClipboardImageCache();
    clearImageSelection();
    clearSearchHighlights();
    m_requestedImageIds.clear();

    m_noteDocument = target;
    {
        const QScopedValueRollback<bool> guard(m_internalFormatUpdate, true);
        setDocument(m_noteDocument);
        if (m_spellChecker != nullptr) {
            m_spellChecker->setTargetDocument(m_noteDocument);
        }
        const int docZoom = m_noteDocument->appliedZoomPercent();
        applyScaledFont();
        if (docZoom != m_zoomPercent) {
            rescaleDocumentFontSizes(docZoom, m_zoomPercent);
        }
    }

    m_docContentsChangedConn =
        connect(m_noteDocument, &QTextDocument::contentsChanged, this, [this]() {
            if (!m_resizingImage && m_selectedImagePosition >= 0 &&
                !inlineImageAtPosition(m_selectedImagePosition).has_value()) {
                clearImageSelection();
            }
            emit activeDocumentContentsChanged();
        });
    if (QAbstractTextDocumentLayout* layout = m_noteDocument->documentLayout(); layout != nullptr) {
        m_docLayoutSizeChangedConn = connect(
            layout, &QAbstractTextDocumentLayout::documentSizeChanged, this,
            [this](const QSizeF&) { triggerVisibleImagesLoad(); }, Qt::QueuedConnection);
    }
    emitFormatStateChanged();
}

void NoteEditor::setPasteMode(PasteMode mode) noexcept {
    m_pasteMode = mode;
    m_promptForRichPasteEnabled = (mode == PasteMode::Prompt);
}

PasteMode NoteEditor::pasteMode() const noexcept {
    return m_pasteMode;
}

void NoteEditor::setPasteNoticeShown(bool shown) noexcept {
    m_pasteNoticeShown = shown;
}

bool NoteEditor::pasteNoticeShown() const noexcept {
    return m_pasteNoticeShown;
}

void NoteEditor::setFirstPasteNoticeCallback(std::function<void()> callback) {
    m_firstPasteNoticeCallback = std::move(callback);
}

void NoteEditor::setPromptForRichPasteEnabled(bool enabled) noexcept {
    m_promptForRichPasteEnabled = enabled;
    m_pasteMode = enabled ? PasteMode::Prompt : PasteMode::PlainText;
}

bool NoteEditor::promptForRichPasteEnabled() const noexcept {
    return m_promptForRichPasteEnabled;
}

void NoteEditor::setRichPasteConfirmCallback(std::function<bool()> callback) {
    m_richPasteConfirmCallback = std::move(callback);
}

void NoteEditor::setImageFilePickerCallback(std::function<QString()> callback) {
    m_imageFilePickerCallback = std::move(callback);
}

std::unique_ptr<QMenu> NoteEditor::createEditorContextMenu(const QPoint& pos) {
    std::unique_ptr<QMenu> menu(pos.isNull() ? createStandardContextMenu()
                                             : createStandardContextMenu(pos));
    if (!menu) {
        return nullptr;
    }

    if (m_spellChecker != nullptr && m_spellChecker->isEnabled()) {
        QTextCursor wordCursor = pos.isNull() ? textCursor() : cursorForPosition(pos);
        wordCursor.select(QTextCursor::WordUnderCursor);
        const QString word = wordCursor.selectedText();
        if (!word.isEmpty() && m_spellChecker->isWordMisspelled(word)) {
            const int wordStart = wordCursor.selectionStart();
            const int wordEnd = wordCursor.selectionEnd();
            QAction* firstAction = menu->actions().isEmpty() ? nullptr : menu->actions().first();

            constexpr int kMaxSuggestions = 5;
            const QStringList allSuggestions = m_spellChecker->suggestions(word);
            const int suggestionCount =
                std::min<int>(static_cast<int>(allSuggestions.size()), kMaxSuggestions);
            for (int i = 0; i < suggestionCount; ++i) {
                const QString suggestion = allSuggestions.at(i);
                auto* suggestionAction = new QAction(suggestion, menu.get());
                QFont boldFont = suggestionAction->font();
                boldFont.setBold(true);
                suggestionAction->setFont(boldFont);
                connect(suggestionAction, &QAction::triggered, this,
                        [this, wordStart, wordEnd, suggestion]() {
                            if (document() == nullptr) {
                                return;
                            }
                            QTextCursor replaceCursor(document());
                            replaceCursor.beginEditBlock();
                            replaceCursor.setPosition(wordStart);
                            replaceCursor.setPosition(wordEnd, QTextCursor::KeepAnchor);
                            replaceCursor.insertText(suggestion);
                            replaceCursor.endEditBlock();
                            setTextCursor(replaceCursor);
                        });
                menu->insertAction(firstAction, suggestionAction);
            }

            auto* ignoreAction = new QAction(QStringLiteral("Ignore Word"), menu.get());
            ignoreAction->setObjectName(QStringLiteral("ignoreWordAction"));
            connect(ignoreAction, &QAction::triggered, this, [this, word]() {
                if (m_spellChecker != nullptr) {
                    m_spellChecker->addWord(word);
                }
            });
            menu->insertAction(firstAction, ignoreAction);
            menu->insertSeparator(firstAction);
        }
    }

    menu->addSeparator();
    QAction* insertImageAction = menu->addAction(QStringLiteral("Insert Image..."));
    connect(insertImageAction, &QAction::triggered, this, &NoteEditor::triggerInsertImageFromFile);
    appendImageContextMenuActions(menu.get(), pos);
    return menu;
}

void NoteEditor::setSpellCheckEnabled(bool enabled) {
    if (m_spellChecker == nullptr) {
        return;
    }
    m_spellChecker->setEnabled(enabled);
}

bool NoteEditor::isSpellCheckEnabled() const noexcept {
    return m_spellChecker != nullptr && m_spellChecker->isEnabled();
}

int NoteEditor::insertInlineImage(const QImage& image) {
    if (image.isNull() || m_noteDocument == nullptr) {
        return 0;
    }

    // Reuse the already-normalized clipboard/burst image when pasting from cache (0 ms,
    // COW-shared); otherwise normalize once to <= 1280px + white-background heuristic (NFR-10,
    // NFR-14).
    const qint64 srcKey = image.cacheKey();
    QImage normalizedImage;
    if (!m_cachedClipboardImage.isNull() && srcKey != 0 &&
        srcKey == m_cachedClipboardImage.cacheKey()) {
        normalizedImage = image;
    } else if (!m_lastNormalizedImage.isNull() && srcKey != 0 &&
               (srcKey == m_lastNormalizedSourceKey ||
                srcKey == m_lastNormalizedImage.cacheKey())) {
        normalizedImage = m_lastNormalizedImage;
        if (m_normalizedCacheTimer != nullptr) {
            m_normalizedCacheTimer->start();
        }
    } else {
        normalizedImage = normalizeInlineImage(image);
        if (!normalizedImage.isNull() &&
            normalizedImage.sizeInBytes() <= kMaxTransientImageCacheBytes) {
            m_lastNormalizedSourceKey = srcKey;
            m_lastNormalizedImage = normalizedImage;
            if (m_normalizedCacheTimer != nullptr) {
                m_normalizedCacheTimer->start();
            }
        } else {
            clearNormalizedImageCache();
        }
    }
    const QSize displaySize = computeInlineDisplaySize(normalizedImage.size());
    if (normalizedImage.isNull() || !displaySize.isValid()) {
        return 0;
    }

    const int tempToken = m_nextPendingImageToken++;
    m_noteDocument->registerPendingImage(tempToken, normalizedImage);

    QTextImageFormat imageFormat;
    imageFormat.setName(QStringLiteral("db://img/pending_%1").arg(tempToken));
    imageFormat.setWidth(static_cast<qreal>(displaySize.width()));
    imageFormat.setHeight(static_cast<qreal>(displaySize.height()));

    QTextCursor cursor = textCursor();
    cursor.beginEditBlock();
    cursor.insertImage(imageFormat);
    cursor.endEditBlock();
    setTextCursor(cursor);

    emit imageInsertRequested(tempToken, normalizedImage);
    return tempToken;
}

bool NoteEditor::resolvePendingImage(int tempToken, ImageId finalId, int width, int height) {
    const bool resolved =
        resolvePendingImageInDocument(m_noteDocument, tempToken, finalId, width, height);
    if (resolved) {
        if (m_noteDocument != nullptr && m_noteDocument->pendingImageCount() == 0) {
            clearClipboardImageCache();
        }
        triggerVisibleImagesLoad();
        if (viewport() != nullptr) {
            viewport()->update();
        }
    }
    return resolved;
}

std::size_t NoteEditor::transientImageCacheBytes() const noexcept {
    std::size_t bytes = 0;
    if (!m_cachedClipboardImage.isNull()) {
        bytes += static_cast<std::size_t>(m_cachedClipboardImage.sizeInBytes());
    }
    if (!m_lastNormalizedImage.isNull() &&
        (m_cachedClipboardImage.isNull() ||
         m_lastNormalizedImage.cacheKey() != m_cachedClipboardImage.cacheKey())) {
        bytes += static_cast<std::size_t>(m_lastNormalizedImage.sizeInBytes());
    }
    return bytes;
}

bool NoteEditor::resolvePendingImageInDocument(NoteDocument* doc, int tempToken, ImageId finalId,
                                               int width, int height, bool retainDecodedInCache) {
    if (doc == nullptr || tempToken <= 0 || finalId <= 0) {
        return false;
    }

    if (retainDecodedInCache) {
        doc->resolvePendingImage(tempToken, finalId);
    } else {
        (void)doc->takePendingImage(tempToken);
    }

    const QString pendingUrl = QStringLiteral("db://img/pending_%1").arg(tempToken);
    const QString finalUrl = QStringLiteral("db://img/%1").arg(finalId);

    struct PendingSpan {
        int start = 0;
        int length = 0;
        QTextImageFormat format;
    };

    std::vector<PendingSpan> spans;
    for (QTextBlock block = doc->begin(); block.isValid(); block = block.next()) {
        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid() || !fragment.charFormat().isImageFormat()) {
                continue;
            }
            QTextImageFormat imgFmt = fragment.charFormat().toImageFormat();
            if (imgFmt.name() != pendingUrl) {
                continue;
            }
            imgFmt.setName(finalUrl);
            if (width > 0 && height > 0) {
                imgFmt.setWidth(static_cast<qreal>(width));
                imgFmt.setHeight(static_cast<qreal>(height));
            }
            spans.push_back(PendingSpan{
                .start = fragment.position(),
                .length = fragment.length(),
                .format = imgFmt,
            });
        }
    }

    if (spans.empty()) {
        return false;
    }

    const bool noHistoryYet = (doc->availableUndoSteps() == 0 && doc->availableRedoSteps() == 0);
    if (noHistoryYet) {
        const bool wasUndoEnabled = doc->isUndoRedoEnabled();
        doc->setUndoRedoEnabled(false);
        QTextCursor editCursor(doc);
        editCursor.beginEditBlock();
        for (const PendingSpan& span : spans) {
            editCursor.setPosition(span.start);
            editCursor.setPosition(span.start + span.length, QTextCursor::KeepAnchor);
            editCursor.setCharFormat(span.format);
        }
        editCursor.endEditBlock();
        doc->setUndoRedoEnabled(wasUndoEnabled);
    } else {
        QTextCursor editCursor(doc);
        editCursor.joinPreviousEditBlock();
        for (const PendingSpan& span : spans) {
            editCursor.setPosition(span.start);
            editCursor.setPosition(span.start + span.length, QTextCursor::KeepAnchor);
            editCursor.setCharFormat(span.format);
        }
        editCursor.endEditBlock();
    }

    return true;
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

int NoteEditor::setSearchQuery(const QString& query) {
    m_searchQuery = query;
    m_searchMatches.clear();
    m_currentSearchMatchIndex = -1;

    if (query.isEmpty() || document() == nullptr) {
        setExtraSelections({});
        return 0;
    }

    QTextCursor searchCursor(document());
    searchCursor.movePosition(QTextCursor::Start);
    while (!searchCursor.isNull()) {
        searchCursor = document()->find(query, searchCursor);
        if (searchCursor.isNull() || !searchCursor.hasSelection()) {
            break;
        }
        m_searchMatches.emplace_back(searchCursor.selectionStart(),
                                     searchCursor.selectionEnd() - searchCursor.selectionStart());
    }

    if (!m_searchMatches.empty()) {
        m_currentSearchMatchIndex = 0;
        applySearchExtraSelections();
        scrollToCurrentSearchMatch();
    } else {
        setExtraSelections({});
    }
    return static_cast<int>(m_searchMatches.size());
}

bool NoteEditor::setCurrentSearchMatchIndex(int index) {
    if (m_searchMatches.empty() || index < 0 ||
        static_cast<std::size_t>(index) >= m_searchMatches.size()) {
        return false;
    }
    m_currentSearchMatchIndex = index;
    applySearchExtraSelections();
    scrollToCurrentSearchMatch();
    return true;
}

bool NoteEditor::nextSearchMatch() {
    if (m_searchMatches.empty()) {
        return false;
    }
    m_currentSearchMatchIndex =
        (m_currentSearchMatchIndex + 1) % static_cast<int>(m_searchMatches.size());
    applySearchExtraSelections();
    scrollToCurrentSearchMatch();
    return true;
}

bool NoteEditor::previousSearchMatch() {
    if (m_searchMatches.empty()) {
        return false;
    }
    const int count = static_cast<int>(m_searchMatches.size());
    m_currentSearchMatchIndex = (m_currentSearchMatchIndex - 1 + count) % count;
    applySearchExtraSelections();
    scrollToCurrentSearchMatch();
    return true;
}

void NoteEditor::clearSearchHighlights() {
    m_searchQuery.clear();
    m_searchQuery.squeeze();
    m_searchMatches.clear();
    m_searchMatches.shrink_to_fit();
    m_currentSearchMatchIndex = -1;
    setExtraSelections({});
}

void NoteEditor::applySearchExtraSelections() {
    if (document() == nullptr || m_searchMatches.empty()) {
        setExtraSelections({});
        return;
    }

    QList<QTextEdit::ExtraSelection> selections;
    selections.reserve(static_cast<qsizetype>(m_searchMatches.size()));
    for (std::size_t i = 0; i < m_searchMatches.size(); ++i) {
        const auto [start, length] = m_searchMatches[i];
        QTextEdit::ExtraSelection sel;
        QTextCursor cursor(document());
        cursor.setPosition(start);
        cursor.setPosition(start + length, QTextCursor::KeepAnchor);
        sel.cursor = cursor;

        const bool isActive = (static_cast<int>(i) == m_currentSearchMatchIndex);
        sel.format.setBackground(isActive ? kSearchActiveBg : kSearchInactiveBg);
        sel.format.setForeground(isActive ? kSearchActiveFg : kSearchInactiveFg);
        selections.append(sel);
    }
    setExtraSelections(selections);
}

void NoteEditor::scrollToCurrentSearchMatch() {
    if (document() == nullptr || m_currentSearchMatchIndex < 0 ||
        static_cast<std::size_t>(m_currentSearchMatchIndex) >= m_searchMatches.size()) {
        return;
    }
    const QScopedValueRollback<bool> navGuard(m_navigatingSearchMatch, true);
    const auto [start, length] =
        m_searchMatches[static_cast<std::size_t>(m_currentSearchMatchIndex)];
    QTextCursor cursor(document());
    cursor.setPosition(start);
    setTextCursor(cursor);
    ensureCursorVisible();

    if (QScrollBar* vbar = verticalScrollBar(); vbar != nullptr && viewport() != nullptr) {
        const QRect matchRect = cursorRect(cursor);
        const int deltaY = matchRect.center().y() - (viewport()->height() / 2);
        vbar->setValue(vbar->value() + deltaY);
    }
}

bool NoteEditor::canInsertFromMimeData(const QMimeData* source) const {
    if (source == nullptr) {
        return false;
    }
    if (source->hasImage() || hasLocalImageFileUrl(source)) {
        return true;
    }
    return QTextEdit::canInsertFromMimeData(source);
}

QString NoteEditor::ingestHtmlEmbeddedImages(const QString& rawHtml,
                                             std::vector<PendingHtmlImage>& pendingOut) {
    if (rawHtml.isEmpty() || m_noteDocument == nullptr) {
        return rawHtml;
    }

    QString out;
    out.reserve(rawHtml.size());
    const qsizetype len = rawHtml.size();
    qsizetype pos = 0;

    while (pos < len) {
        const qsizetype lt = rawHtml.indexOf(QLatin1Char('<'), pos);
        if (lt < 0) {
            out.append(QStringView(rawHtml).sliced(pos));
            break;
        }
        out.append(QStringView(rawHtml).sliced(pos, lt - pos));

        // Find the closing '>' while skipping quoted attribute values.
        qsizetype gt = lt + 1;
        QChar activeQuote;
        while (gt < len) {
            const QChar ch = rawHtml[gt];
            if (!activeQuote.isNull()) {
                if (ch == activeQuote) {
                    activeQuote = QChar{};
                }
            } else if (ch == QLatin1Char('"') || ch == QLatin1Char('\'')) {
                activeQuote = ch;
            } else if (ch == QLatin1Char('>')) {
                break;
            }
            ++gt;
        }
        if (gt >= len) {
            out.append(QStringView(rawHtml).sliced(lt));
            break;
        }

        const QString fullTag = rawHtml.sliced(lt, gt - lt + 1);
        pos = gt + 1;

        static const QRegularExpression kImgOpenRegex(QStringLiteral(R"(^<img(?:\s|/|>))"),
                                                      QRegularExpression::CaseInsensitiveOption);
        if (!kImgOpenRegex.match(fullTag).hasMatch()) {
            out.append(fullTag);
            continue;
        }

        const QString rawSrc = extractTagAttribute(fullTag, QStringLiteral("src"));
        const QString decodedSrc = decodeBasicHtmlEntities(rawSrc).trimmed();
        if (decodedSrc.isEmpty()) {
            out.append(fullTag);
            continue;
        }

        QImage decoded;
        if (decodedSrc.startsWith(QLatin1StringView("data:image/"), Qt::CaseInsensitive)) {
            decoded = decodeDataImageUri(decodedSrc);
        } else if (decodedSrc.startsWith(QLatin1StringView("file:"), Qt::CaseInsensitive)) {
            const QUrl fileUrl(decodedSrc);
            if (fileUrl.isLocalFile()) {
                const QString localPath = fileUrl.toLocalFile();
                if (!localPath.isEmpty() && !QImageReader::imageFormat(localPath).isEmpty()) {
                    decoded = loadLocalImageFile(localPath);
                }
            }
        } else {
            // Leave db://img/... and remote http(s)://... untouched for HtmlSanitizer (NFR-18).
            out.append(fullTag);
            continue;
        }

        if (decoded.isNull()) {
            // Drop undecodable local/data image safely via HtmlSanitizer.
            out.append(fullTag);
            continue;
        }

        const QImage normalized = normalizeInlineImage(decoded);
        const QSize displaySize = computeInlineDisplaySize(normalized.size());
        if (normalized.isNull() || !displaySize.isValid()) {
            continue;
        }

        // Preserve valid smaller explicit dimensions from HTML, never exceeding displaySize.
        QSize targetSize = displaySize;
        bool okW = false;
        bool okH = false;
        const int htmlW =
            decodeBasicHtmlEntities(extractTagAttribute(fullTag, QStringLiteral("width")))
                .trimmed()
                .toInt(&okW);
        const int htmlH =
            decodeBasicHtmlEntities(extractTagAttribute(fullTag, QStringLiteral("height")))
                .trimmed()
                .toInt(&okH);
        if (okW && okH && htmlW > 0 && htmlH > 0 && htmlW <= displaySize.width() &&
            htmlH <= displaySize.height()) {
            targetSize = QSize(htmlW, htmlH);
        }

        const int tempToken = m_nextPendingImageToken++;
        m_noteDocument->registerPendingImage(tempToken, normalized);
        pendingOut.push_back(PendingHtmlImage{.token = tempToken, .image = normalized});

        QString replacement = QStringLiteral("<img src=\"db://img/pending_%1\" width=\"%2\" "
                                             "height=\"%3\"")
                                  .arg(tempToken)
                                  .arg(targetSize.width())
                                  .arg(targetSize.height());
        const QString rawAlt = extractTagAttribute(fullTag, QStringLiteral("alt"));
        if (!rawAlt.isEmpty()) {
            replacement += QStringLiteral(" alt=\"%1\"")
                               .arg(escapeHtmlAttrValue(decodeBasicHtmlEntities(rawAlt)));
        }
        replacement += QLatin1Char('>');
        out.append(replacement);
    }

    return out;
}

void NoteEditor::normalizePastedBlocks(QTextCursor& editCursor, int startBlockNum,
                                       int endBlockNum) {
    if (m_noteDocument == nullptr) {
        return;
    }
    const int lastValid = std::max(0, m_noteDocument->blockCount() - 1);
    const int first = std::clamp(startBlockNum, 0, lastValid);
    const int last = std::clamp(endBlockNum, first, lastValid);

    for (int blockNum = first; blockNum <= last; ++blockNum) {
        const QTextBlock block = m_noteDocument->findBlockByNumber(blockNum);
        if (!block.isValid()) {
            continue;
        }

        const QTextBlockFormat blockFmt = block.blockFormat();
        if (!qFuzzyIsNull(blockFmt.topMargin()) || !qFuzzyIsNull(blockFmt.bottomMargin())) {
            QTextBlockFormat marginReset;
            marginReset.setTopMargin(0.0);
            marginReset.setBottomMargin(0.0);
            editCursor.setPosition(block.position());
            editCursor.mergeBlockFormat(marginReset);
        }

        const int headingLvl = blockFmt.headingLevel();
        if (headingLvl > 0 && block.length() > 1) {
            const int clampedLvl = std::clamp(headingLvl, 1, 3);
            const int baseSize = pastedHeadingPointSize(clampedLvl);
            const qreal scaledSize =
                static_cast<qreal>(baseSize) * (static_cast<qreal>(m_zoomPercent) / 100.0);
            QTextCharFormat headingCharFmt;
            headingCharFmt.setFontPointSize(scaledSize);
            headingCharFmt.setProperty(note_editor_detail::kBasePointSizeProperty, baseSize);
            headingCharFmt.setFontWeight(QFont::Bold);
            editCursor.setPosition(block.position());
            editCursor.setPosition(block.position() + block.length() - 1, QTextCursor::KeepAnchor);
            editCursor.mergeCharFormat(headingCharFmt);
            continue;
        }

        if (m_zoomPercent == kDefaultZoomPercent) {
            continue;
        }

        struct ZoomSpan {
            int start = 0;
            int length = 0;
            int baseSize = kDefaultFontPointSize;
            qreal targetSize = static_cast<qreal>(kDefaultFontPointSize);
        };
        std::vector<ZoomSpan> spans;
        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment frag = it.fragment();
            if (!frag.isValid() || frag.charFormat().isImageFormat()) {
                continue;
            }
            const QTextCharFormat fragFmt = frag.charFormat();
            if (!fragFmt.hasProperty(note_editor_detail::kBasePointSizeProperty) &&
                fragFmt.fontPointSize() > 0.0) {
                const int baseSize = std::clamp(qRound(fragFmt.fontPointSize()),
                                                note_editor_detail::kMinFontPointSize,
                                                note_editor_detail::kMaxFontPointSize);
                const qreal targetSize =
                    static_cast<qreal>(baseSize) * (static_cast<qreal>(m_zoomPercent) / 100.0);
                spans.push_back(ZoomSpan{frag.position(), frag.length(), baseSize, targetSize});
            }
        }
        for (const ZoomSpan& span : spans) {
            QTextCharFormat charFmt;
            charFmt.setProperty(note_editor_detail::kBasePointSizeProperty, span.baseSize);
            charFmt.setFontPointSize(span.targetSize);
            editCursor.setPosition(span.start);
            editCursor.setPosition(span.start + span.length, QTextCursor::KeepAnchor);
            editCursor.mergeCharFormat(charFmt);
        }
    }
}

bool NoteEditor::insertSanitizedHtml(const QString& rawHtml) {
    if (m_noteDocument == nullptr || rawHtml.isEmpty()) {
        return false;
    }

    std::vector<PendingHtmlImage> pendingImages;
    const QString htmlWithPending = ingestHtmlEmbeddedImages(rawHtml, pendingImages);
    const QString sanitizedHtml = HtmlSanitizer::sanitize(htmlWithPending);
    if (sanitizedHtml.isEmpty()) {
        for (const PendingHtmlImage& pending : pendingImages) {
            (void)m_noteDocument->takePendingImage(pending.token);
        }
        return false;
    }

    QTextCursor cursor = textCursor();
    const int startBlockNum = cursor.hasSelection()
                                  ? m_noteDocument->findBlock(cursor.selectionStart()).blockNumber()
                                  : cursor.blockNumber();

    cursor.beginEditBlock();
    {
        const bool prevAutoSpacing = m_noteDocument->isAutoLineSpacingEnabled();
        m_noteDocument->setAutoLineSpacingEnabled(false);
        cursor.insertHtml(sanitizedHtml);
        const int endPos = cursor.position();
        const int endBlockNum = m_noteDocument->findBlock(endPos).blockNumber();
        normalizePastedBlocks(cursor, startBlockNum, endBlockNum);
        m_noteDocument->applyLineSpacingToBlocks(cursor, startBlockNum, endBlockNum);
        m_noteDocument->setAutoLineSpacingEnabled(prevAutoSpacing);
        cursor.setPosition(endPos);
    }
    cursor.endEditBlock();

    setTextCursor(cursor);

    if (!pendingImages.empty()) {
        QSet<QString> presentPendingUrls;
        for (QTextBlock block = m_noteDocument->begin(); block.isValid(); block = block.next()) {
            for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
                const QTextFragment frag = it.fragment();
                if (frag.isValid() && frag.charFormat().isImageFormat()) {
                    const QString name = frag.charFormat().toImageFormat().name();
                    if (name.startsWith(QLatin1StringView("db://img/pending_"))) {
                        presentPendingUrls.insert(name);
                    }
                }
            }
        }
        for (const PendingHtmlImage& pending : pendingImages) {
            const QString pendingUrl = QStringLiteral("db://img/pending_%1").arg(pending.token);
            if (presentPendingUrls.contains(pendingUrl)) {
                emit imageInsertRequested(pending.token, pending.image);
            } else {
                (void)m_noteDocument->takePendingImage(pending.token);
            }
        }
    }

    return true;
}

void NoteEditor::insertFromMimeData(const QMimeData* source) {
    if (source == nullptr) {
        return;
    }

    const QClipboard* clipboard = QApplication::clipboard();
    const bool isClipboardSource = (clipboard != nullptr && source == clipboard->mimeData());
    const bool hasExternalRichText = source->hasHtml() && htmlHasVisibleText(source->html());

    if (hasExternalRichText && !m_pasteNoticeShown && m_firstPasteNoticeCallback) {
        m_pasteNoticeShown = true;
        m_firstPasteNoticeCallback();
    }

    // Handle external rich text before image-only shortcuts so mixed clipboards (text + image)
    // from browsers, Word, or LibreOffice do not discard the text.
    if (hasExternalRichText) {
        if (m_pasteMode == PasteMode::RichText) {
            if (insertSanitizedHtml(source->html())) {
                return;
            }
        } else if (m_promptForRichPasteEnabled && m_richPasteConfirmCallback) {
            if (m_richPasteConfirmCallback()) {
                if (insertSanitizedHtml(source->html())) {
                    return;
                }
            } else if (source->hasText()) {
                insertPlainText(source->text());
                return;
            }
        } else if (m_pasteMode == PasteMode::PlainText && source->hasText() &&
                   !source->text().trimmed().isEmpty()) {
            insertPlainText(source->text());
            return;
        }
    }

    if (isClipboardSource && !m_cachedClipboardImage.isNull()) {
        if (m_clipboardCacheTimer != nullptr) {
            m_clipboardCacheTimer->start();
        }
        insertInlineImage(m_cachedClipboardImage);
        return;
    }

    if (source->hasImage()) {
        QImage image = qvariant_cast<QImage>(source->imageData());
        if (image.isNull() && source->imageData().canConvert<QPixmap>()) {
            image = qvariant_cast<QPixmap>(source->imageData()).toImage();
        }
        if (!image.isNull()) {
            if (isClipboardSource) {
                const QImage normalized = normalizeInlineImage(image);
                if (!normalized.isNull() &&
                    normalized.sizeInBytes() <= kMaxTransientImageCacheBytes) {
                    m_cachedClipboardImage = normalized;
                    if (m_clipboardCacheTimer != nullptr) {
                        m_clipboardCacheTimer->start();
                    }
                    insertInlineImage(m_cachedClipboardImage);
                } else {
                    clearClipboardImageCache();
                    insertInlineImage(normalized);
                }
            } else {
                insertInlineImage(image);
            }
            return;
        }
    }

    if (source->hasUrls()) {
        bool insertedAny = false;
        const QList<QUrl> urls = source->urls();
        for (const QUrl& url : urls) {
            if (!url.isLocalFile()) {
                continue;
            }
            const QImage image = loadLocalImageFile(url.toLocalFile());
            if (!image.isNull()) {
                if (isClipboardSource && urls.size() == 1) {
                    const QImage normalized = normalizeInlineImage(image);
                    if (!normalized.isNull() &&
                        normalized.sizeInBytes() <= kMaxTransientImageCacheBytes) {
                        m_cachedClipboardImage = normalized;
                        if (m_clipboardCacheTimer != nullptr) {
                            m_clipboardCacheTimer->start();
                        }
                        insertInlineImage(m_cachedClipboardImage);
                    } else {
                        clearClipboardImageCache();
                        insertInlineImage(normalized);
                    }
                } else {
                    insertInlineImage(image);
                }
                insertedAny = true;
            }
        }
        if (insertedAny) {
            return;
        }
    }

    if (source->hasText()) {
        insertPlainText(source->text());
    }
}

void NoteEditor::keyPressEvent(QKeyEvent* event) {
    if (event != nullptr && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) &&
        (event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier |
                               Qt::MetaModifier)) == Qt::NoModifier) {
        QTextCursor cursor = textCursor();
        // Work around Qt 6 QWidgetTextControl swallowing Enter on an empty paragraph that
        // carries a non-default blockFormat (such as our 125% ProportionalHeight line spacing):
        // instead of clearing the line spacing and staying on the same line, always insert a
        // new paragraph below and keep the cursor visible.
        if (!cursor.hasSelection() && cursor.currentList() == nullptr && cursor.block().isValid() &&
            cursor.block().text().isEmpty() && cursor.blockFormat().headingLevel() == 0) {
            cursor.beginEditBlock();
            cursor.insertBlock();
            cursor.endEditBlock();
            setTextCursor(cursor);
            ensureCursorVisible();
            event->accept();
            return;
        }
    }

    QTextEdit::keyPressEvent(event);
}

void NoteEditor::contextMenuEvent(QContextMenuEvent* event) {
    if (event == nullptr) {
        return;
    }
    std::unique_ptr<QMenu> menu = createEditorContextMenu(event->pos());
    if (menu) {
        menu->exec(event->globalPos());
    }
}

void NoteEditor::triggerInsertImageFromFile() {
    QString filePath;
    if (m_imageFilePickerCallback) {
        filePath = m_imageFilePickerCallback();
    } else {
        filePath = QFileDialog::getOpenFileName(
            this, QStringLiteral("Insert Image"), QString{},
            QStringLiteral("Images (*.png *.jpg *.jpeg *.webp *.bmp *.gif);;All Files (*)"));
    }

    if (filePath.isEmpty()) {
        return;
    }

    const QImage image = loadLocalImageFile(filePath);
    if (!image.isNull()) {
        insertInlineImage(image);
    }
}

void NoteEditor::emitFormatStateChanged() {
    emit formatStateChanged(currentFormatState());
}

void NoteEditor::clearClipboardImageCache() {
    m_cachedClipboardImage = QImage{};
    if (m_clipboardCacheTimer != nullptr) {
        m_clipboardCacheTimer->stop();
    }
    clearNormalizedImageCache();
}

void NoteEditor::clearNormalizedImageCache() {
    m_lastNormalizedSourceKey = 0;
    m_lastNormalizedImage = QImage{};
    if (m_normalizedCacheTimer != nullptr) {
        m_normalizedCacheTimer->stop();
    }
}

QImage NoteEditor::normalizeInlineImage(const QImage& image) {
    if (image.isNull()) {
        return {};
    }
    QImage normalized = image;
    if (normalized.width() > kMaxInlineImageWidthPx ||
        normalized.height() > kMaxInlineImageHeightPx) {
        normalized = normalized.scaled(kMaxInlineImageWidthPx, kMaxInlineImageHeightPx,
                                       Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    return ImagePipeline::applyWhiteBackgroundIfNeeded(normalized);
}

} // namespace ste
