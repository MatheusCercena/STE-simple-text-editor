#include "ui/NoteEditor.h"
#include "ui/NoteEditor_Internal.h"

#include <QBrush>
#include <QChar>
#include <QColor>
#include <QFont>
#include <QString>
#include <QStringList>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFormat>
#include <QTextFragment>
#include <QTextList>
#include <QTextListFormat>
#include <QtGlobal>

#include <algorithm>
#include <vector>

namespace ste {

namespace {

using note_editor_detail::kBasePointSizeProperty;
using note_editor_detail::kMaxFontPointSize;
using note_editor_detail::kMinFontPointSize;

constexpr int kMaxIndentLevel = 10;
constexpr int kHeading1PointSize = 20;
constexpr int kHeading2PointSize = 16;
constexpr int kHeading3PointSize = 13;

// Custom QTextFormat property key (above UserProperty) marking arrow-prefixed list blocks.
constexpr int kArrowListProperty = QTextFormat::UserProperty + 2;

const QString& arrowPrefix() {
    static const QString kPrefix = QStringLiteral("\u2192 ");
    return kPrefix;
}

int headingPointSize(int level) noexcept {
    switch (level) {
    case 1:
        return kHeading1PointSize;
    case 2:
        return kHeading2PointSize;
    case 3:
        return kHeading3PointSize;
    default:
        return kDefaultFontPointSize;
    }
}

std::vector<QTextBlock> selectedBlocks(const QTextCursor& cursor, const QTextDocument* doc) {
    std::vector<QTextBlock> blocks;
    if (doc == nullptr) {
        return blocks;
    }

    const int startPos = cursor.hasSelection() ? cursor.selectionStart() : cursor.position();
    const int endPos = cursor.hasSelection() ? cursor.selectionEnd() : cursor.position();

    QTextBlock block = doc->findBlock(startPos);
    const QTextBlock lastBlock = doc->findBlock(endPos);
    while (block.isValid()) {
        blocks.push_back(block);
        if (block == lastBlock) {
            break;
        }
        block = block.next();
    }
    return blocks;
}

bool isArrowBlock(const QTextBlock& block) {
    if (!block.isValid()) {
        return false;
    }
    if (block.blockFormat().boolProperty(kArrowListProperty)) {
        return true;
    }
    return block.textList() == nullptr && block.text().startsWith(arrowPrefix());
}

void stripArrowPrefixFromBlock(QTextCursor& cursor, const QTextBlock& block) {
    if (!block.isValid()) {
        return;
    }
    const QString text = block.text();
    if (text.startsWith(arrowPrefix())) {
        cursor.setPosition(block.position());
        cursor.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor,
                            static_cast<int>(arrowPrefix().size()));
        cursor.removeSelectedText();
    }
    if (block.blockFormat().hasProperty(kArrowListProperty)) {
        QTextBlockFormat blockFmt;
        blockFmt.setProperty(kArrowListProperty, false);
        cursor.setPosition(block.position());
        cursor.mergeBlockFormat(blockFmt);
    }
}

void detachBlockFromList(const QTextBlock& block) {
    if (!block.isValid()) {
        return;
    }
    if (QTextList* list = block.textList(); list != nullptr) {
        list->remove(block);
    }
}

void adjustSelectedBlocksIndent(QTextEdit& editor, int delta) {
    if (editor.document() == nullptr) {
        return;
    }
    QTextCursor cursor = editor.textCursor();
    const int originalStart = cursor.selectionStart();
    const int originalEnd = cursor.selectionEnd();
    const bool hadSelection = cursor.hasSelection();

    cursor.beginEditBlock();
    const std::vector<QTextBlock> blocks = selectedBlocks(cursor, editor.document());
    for (const QTextBlock& block : blocks) {
        QTextBlockFormat blockFmt = block.blockFormat();
        const int nextIndent = std::clamp(blockFmt.indent() + delta, 0, kMaxIndentLevel);
        if (nextIndent != blockFmt.indent()) {
            blockFmt.setIndent(nextIndent);
            QTextCursor blockCursor(block);
            blockCursor.setBlockFormat(blockFmt);
        }
    }
    cursor.endEditBlock();

    if (hadSelection) {
        cursor.setPosition(originalStart);
        cursor.setPosition(originalEnd, QTextCursor::KeepAnchor);
        editor.setTextCursor(cursor);
    }
}

} // namespace

void NoteEditor::setCuratedFontCategory(FontCategory category) {
    m_defaultFontCategory = category;
    applyScaledFont();
    emitFormatStateChanged();
}

void NoteEditor::applyFontCategory(FontCategory category) {
    const CuratedFontSpec& spec = FontRegistry::specForCategory(category);
    const QStringList families{
        QString::fromLatin1(spec.primaryFamily),
        QString::fromLatin1(spec.fallbackFamily),
        QString::fromLatin1(spec.genericFamily),
    };

    QTextCharFormat fmt;
    fmt.setFontFamilies(families);
    applyCharFormat(fmt);
    emitFormatStateChanged();
}

void NoteEditor::applyFontPointSize(int pointSize) {
    const int clamped = std::clamp(pointSize, kMinFontPointSize, kMaxFontPointSize);
    const qreal scaledPointSize =
        static_cast<qreal>(clamped) * (static_cast<qreal>(m_zoomPercent) / 100.0);

    QTextCharFormat fmt;
    fmt.setFontPointSize(scaledPointSize);
    fmt.setProperty(kBasePointSizeProperty, clamped);
    applyCharFormat(fmt);
    emitFormatStateChanged();
}

void NoteEditor::applyHeadingLevel(int level) {
    if (document() == nullptr) {
        return;
    }
    const int clampedLevel = std::clamp(level, 0, 3);
    const int baseSize = headingPointSize(clampedLevel);
    const qreal scaledSize =
        static_cast<qreal>(baseSize) * (static_cast<qreal>(m_zoomPercent) / 100.0);
    const int weight = clampedLevel > 0 ? QFont::Bold : QFont::Normal;

    QTextCursor cursor = textCursor();
    const int originalStart = cursor.selectionStart();
    const int originalEnd = cursor.selectionEnd();
    const bool hadSelection = cursor.hasSelection();

    cursor.beginEditBlock();
    const std::vector<QTextBlock> blocks = selectedBlocks(cursor, document());
    for (const QTextBlock& block : blocks) {
        QTextBlockFormat blockFmt;
        blockFmt.setHeadingLevel(clampedLevel);
        QTextCursor blockCursor(block);
        blockCursor.mergeBlockFormat(blockFmt);

        if (block.length() > 1) {
            blockCursor.setPosition(block.position());
            blockCursor.setPosition(block.position() + block.length() - 1, QTextCursor::KeepAnchor);
            QTextCharFormat charFmt;
            charFmt.setFontPointSize(scaledSize);
            charFmt.setProperty(kBasePointSizeProperty, baseSize);
            charFmt.setFontWeight(weight);
            blockCursor.mergeCharFormat(charFmt);
        }
    }
    cursor.endEditBlock();

    QTextCharFormat currentFmt;
    currentFmt.setFontPointSize(scaledSize);
    currentFmt.setProperty(kBasePointSizeProperty, baseSize);
    currentFmt.setFontWeight(weight);
    mergeCurrentCharFormat(currentFmt);

    if (hadSelection) {
        cursor.setPosition(originalStart);
        cursor.setPosition(originalEnd, QTextCursor::KeepAnchor);
        setTextCursor(cursor);
    }
    emitFormatStateChanged();
}

void NoteEditor::toggleBold() {
    const bool currentlyBold = currentCharFormat().fontWeight() >= QFont::Bold;
    QTextCharFormat fmt;
    fmt.setFontWeight(currentlyBold ? QFont::Normal : QFont::Bold);
    applyCharFormat(fmt);
    emitFormatStateChanged();
}

void NoteEditor::toggleItalic() {
    QTextCharFormat fmt;
    fmt.setFontItalic(!currentCharFormat().fontItalic());
    applyCharFormat(fmt);
    emitFormatStateChanged();
}

void NoteEditor::toggleUnderline() {
    QTextCharFormat fmt;
    fmt.setFontUnderline(!currentCharFormat().fontUnderline());
    applyCharFormat(fmt);
    emitFormatStateChanged();
}

void NoteEditor::setTextColorValue(const QColor& color) {
    if (!color.isValid()) {
        return;
    }
    QTextCharFormat fmt;
    fmt.setForeground(color);
    applyCharFormat(fmt);
    emitFormatStateChanged();
}

void NoteEditor::setHighlightColorValue(const QColor& color) {
    QTextCharFormat fmt;
    if (!color.isValid() || color == Qt::transparent) {
        fmt.setBackground(Qt::NoBrush);
    } else {
        fmt.setBackground(color);
    }
    applyCharFormat(fmt);
    emitFormatStateChanged();
}

void NoteEditor::toggleSelectionCase() {
    QTextCursor cursor = textCursor();
    if (!cursor.hasSelection() || document() == nullptr) {
        return;
    }

    const int selStart = cursor.selectionStart();
    const int selEnd = cursor.selectionEnd();
    const QString rawSelected = cursor.selectedText();

    bool hasLetters = false;
    bool hasLowercase = false;
    for (const QChar ch : rawSelected) {
        if (ch == QChar::ParagraphSeparator || ch == QChar::ObjectReplacementCharacter) {
            continue;
        }
        if (ch.isLetter()) {
            hasLetters = true;
            if (ch.isLower()) {
                hasLowercase = true;
                break;
            }
        }
    }
    if (!hasLetters) {
        return;
    }
    const bool toUpper = hasLowercase;

    struct Slice {
        int start = 0;
        int length = 0;
        QString text;
        QTextCharFormat format;
    };
    std::vector<Slice> slices;

    const std::vector<QTextBlock> blocks = selectedBlocks(cursor, document());
    for (const QTextBlock& block : blocks) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment frag = it.fragment();
            if (!frag.isValid()) {
                continue;
            }
            const int fragStart = frag.position();
            const int fragEnd = fragStart + frag.length();
            const int overlapStart = std::max(fragStart, selStart);
            const int overlapEnd = std::min(fragEnd, selEnd);
            if (overlapStart >= overlapEnd) {
                continue;
            }
            const QString fragText = frag.text();
            if (fragText.contains(QChar::ObjectReplacementCharacter)) {
                continue;
            }
            const int localOffset = overlapStart - fragStart;
            const int localLen = overlapEnd - overlapStart;
            const QString sliceText = fragText.mid(localOffset, localLen);
            const QString converted = toUpper ? sliceText.toUpper() : sliceText.toLower();
            if (converted != sliceText) {
                slices.push_back(Slice{overlapStart, localLen, converted, frag.charFormat()});
            }
        }
    }

    if (slices.empty()) {
        return;
    }

    cursor.beginEditBlock();
    for (auto it = slices.rbegin(); it != slices.rend(); ++it) {
        cursor.setPosition(it->start);
        cursor.setPosition(it->start + it->length, QTextCursor::KeepAnchor);
        cursor.insertText(it->text, it->format);
    }
    cursor.endEditBlock();

    cursor.setPosition(selStart);
    cursor.setPosition(selEnd, QTextCursor::KeepAnchor);
    setTextCursor(cursor);
    emitFormatStateChanged();
}

void NoteEditor::setParagraphAlignment(Qt::Alignment alignment) {
    Qt::Alignment normalized = Qt::AlignLeft;
    if (alignment & Qt::AlignHCenter) {
        normalized = Qt::AlignHCenter;
    } else if (alignment & Qt::AlignRight) {
        normalized = Qt::AlignRight;
    } else if (alignment & Qt::AlignJustify) {
        normalized = Qt::AlignJustify;
    }

    setAlignment(normalized);
    emitFormatStateChanged();
}

void NoteEditor::increaseIndent() {
    adjustSelectedBlocksIndent(*this, +1);
    emitFormatStateChanged();
}

void NoteEditor::decreaseIndent() {
    adjustSelectedBlocksIndent(*this, -1);
    emitFormatStateChanged();
}

void NoteEditor::setListStyle(EditorListStyle style) {
    if (document() == nullptr) {
        return;
    }
    QTextCursor cursor = textCursor();
    const int startBlockNum = document()->findBlock(cursor.selectionStart()).blockNumber();
    const int endBlockNum = document()->findBlock(cursor.selectionEnd()).blockNumber();

    cursor.beginEditBlock();

    // First remove any arrow prefixes if switching away from Arrow style.
    if (style != EditorListStyle::Arrow) {
        for (int b = endBlockNum; b >= startBlockNum; --b) {
            const QTextBlock block = document()->findBlockByNumber(b);
            stripArrowPrefixFromBlock(cursor, block);
        }
    }

    const QTextBlock firstBlock = document()->findBlockByNumber(startBlockNum);
    const QTextBlock lastBlock = document()->findBlockByNumber(endBlockNum);
    if (!firstBlock.isValid() || !lastBlock.isValid()) {
        cursor.endEditBlock();
        return;
    }

    if (style == EditorListStyle::None) {
        for (int b = startBlockNum; b <= endBlockNum; ++b) {
            detachBlockFromList(document()->findBlockByNumber(b));
        }
    } else if (style == EditorListStyle::Arrow) {
        for (int b = endBlockNum; b >= startBlockNum; --b) {
            const QTextBlock block = document()->findBlockByNumber(b);
            detachBlockFromList(block);
            if (!block.text().startsWith(arrowPrefix())) {
                cursor.setPosition(block.position());
                cursor.insertText(arrowPrefix());
            }
            QTextBlockFormat blockFmt;
            blockFmt.setProperty(kArrowListProperty, true);
            cursor.setPosition(block.position());
            cursor.mergeBlockFormat(blockFmt);
        }
    } else {
        QTextListFormat listFmt;
        listFmt.setStyle(style == EditorListStyle::Numbered ? QTextListFormat::ListDecimal
                                                            : QTextListFormat::ListDisc);
        cursor.setPosition(firstBlock.position());
        cursor.setPosition(lastBlock.position(), QTextCursor::KeepAnchor);
        cursor.createList(listFmt);
    }

    cursor.endEditBlock();

    // Keep caret on the updated first block so state readout reflects the applied list.
    const QTextBlock updatedFirst = document()->findBlockByNumber(startBlockNum);
    if (updatedFirst.isValid() && !textCursor().hasSelection()) {
        QTextCursor endCursor = textCursor();
        endCursor.setPosition(updatedFirst.position() + updatedFirst.length() - 1);
        setTextCursor(endCursor);
    }
    emitFormatStateChanged();
}

void NoteEditor::toggleListStyle(EditorListStyle style) {
    if (style == EditorListStyle::None || currentFormatState().listStyle == style) {
        setListStyle(EditorListStyle::None);
    } else {
        setListStyle(style);
    }
}

EditorFormatState NoteEditor::currentFormatState() const {
    EditorFormatState state;
    const QTextCursor cursor = textCursor();
    const QTextCharFormat charFmt = currentCharFormat();
    const QTextBlockFormat blockFmt = cursor.blockFormat();

    state.fontCategory = fontCategoryForFormat(charFmt);
    state.fontPointSize = logicalPointSizeForFormat(charFmt);
    state.headingLevel = std::clamp(blockFmt.headingLevel(), 0, 3);
    state.bold = charFmt.fontWeight() >= QFont::Bold;
    state.italic = charFmt.fontItalic();
    state.underline = charFmt.fontUnderline();

    const QBrush fg = charFmt.foreground();
    state.textColor = (fg.style() != Qt::NoBrush && fg.color().isValid()) ? fg.color() : Qt::white;

    const QBrush bg = charFmt.background();
    if (bg.style() != Qt::NoBrush && bg.color().isValid() && bg.color() != Qt::transparent) {
        state.highlightColor = bg.color();
    } else {
        state.highlightColor = QColor();
    }

    const Qt::Alignment align = blockFmt.alignment();
    if (align & Qt::AlignHCenter) {
        state.alignment = Qt::AlignHCenter;
    } else if (align & Qt::AlignRight) {
        state.alignment = Qt::AlignRight;
    } else if (align & Qt::AlignJustify) {
        state.alignment = Qt::AlignJustify;
    } else {
        state.alignment = Qt::AlignLeft;
    }

    state.indent = blockFmt.indent();

    if (const QTextList* list = cursor.currentList(); list != nullptr) {
        const QTextListFormat::Style listStyle = list->format().style();
        state.listStyle = (listStyle == QTextListFormat::ListDecimal ||
                           listStyle == QTextListFormat::ListLowerAlpha ||
                           listStyle == QTextListFormat::ListUpperAlpha ||
                           listStyle == QTextListFormat::ListLowerRoman ||
                           listStyle == QTextListFormat::ListUpperRoman)
                              ? EditorListStyle::Numbered
                              : EditorListStyle::Bullet;
    } else if (isArrowBlock(cursor.block())) {
        state.listStyle = EditorListStyle::Arrow;
    } else {
        state.listStyle = EditorListStyle::None;
    }

    state.zoomPercent = m_zoomPercent;
    if (document() != nullptr) {
        state.canUndo = document()->isUndoAvailable();
        state.canRedo = document()->isRedoAvailable();
    }
    state.hasSelection = cursor.hasSelection();
    return state;
}

void NoteEditor::applyCharFormat(const QTextCharFormat& format) {
    // QTextEdit::mergeCurrentCharFormat applies to the active selection in a single undo
    // step when text is selected, or updates the typing format otherwise.
    mergeCurrentCharFormat(format);
}

int NoteEditor::logicalPointSizeForFormat(const QTextCharFormat& format) const {
    if (format.hasProperty(kBasePointSizeProperty)) {
        return format.intProperty(kBasePointSizeProperty);
    }
    if (format.fontPointSize() > 0.0 && m_zoomPercent > 0) {
        return qRound(format.fontPointSize() * 100.0 / static_cast<qreal>(m_zoomPercent));
    }
    return qRound(m_baseFontPointSize);
}

FontCategory NoteEditor::fontCategoryForFormat(const QTextCharFormat& format) const {
    const QStringList families = format.fontFamilies().toStringList();
    for (const QString& family : families) {
        if (const auto spec = FontRegistry::findSpecByFamily(family); spec.has_value()) {
            return spec->category;
        }
    }
    return m_defaultFontCategory;
}

} // namespace ste
