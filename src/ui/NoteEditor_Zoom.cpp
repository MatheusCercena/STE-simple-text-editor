#include "ui/NoteDocument.h"
#include "ui/NoteEditor.h"
#include "ui/NoteEditor_Internal.h"

#include <QFont>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QString>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFragment>
#include <QWheelEvent>
#include <QtGlobal>

#include <algorithm>
#include <vector>

namespace ste {

using note_editor_detail::kBasePointSizeProperty;
using note_editor_detail::kMaxFontPointSize;
using note_editor_detail::kMinFontPointSize;

void NoteEditor::loadLogicalHtml(const QString& html) {
    if (m_noteDocument == nullptr) {
        return;
    }
    const QScopedValueRollback<bool> guard(m_internalFormatUpdate, true);
    applyScaledFont();
    setHtml(html);
    m_noteDocument->setAppliedZoomPercent(kDefaultZoomPercent);
    if (m_zoomPercent != kDefaultZoomPercent) {
        rescaleDocumentFontSizes(kDefaultZoomPercent, m_zoomPercent);
    }
    m_noteDocument->setModified(false);
}

QString NoteEditor::toLogicalHtml() const {
    if (m_noteDocument == nullptr) {
        return {};
    }
    QString html = m_noteDocument->toHtml();
    if (m_zoomPercent == kDefaultZoomPercent || m_zoomPercent <= 0) {
        return html;
    }

    // Rewrite zoomed CSS font-size:<N>pt strictly inside HTML tags (<...>) instead of calling
    // m_noteDocument->clone(), avoiding a full duplicate QTextDocument allocation on save.
    static const QRegularExpression kFontSizePtRegex(
        QStringLiteral(R"re((font-size\s*:\s*)([0-9]+(?:\.[0-9]+)?)pt)re"),
        QRegularExpression::CaseInsensitiveOption);

    QString out;
    out.reserve(html.size());
    qsizetype cursor = 0;
    const qsizetype len = html.size();

    while (cursor < len) {
        const qsizetype tagStart = html.indexOf(QLatin1Char('<'), cursor);
        if (tagStart < 0) {
            out.append(QStringView(html).sliced(cursor));
            break;
        }
        if (tagStart > cursor) {
            out.append(QStringView(html).sliced(cursor, tagStart - cursor));
        }

        const qsizetype tagEnd = html.indexOf(QLatin1Char('>'), tagStart + 1);
        if (tagEnd < 0) {
            out.append(QStringView(html).sliced(tagStart));
            break;
        }

        const QStringView tag = QStringView(html).sliced(tagStart, tagEnd - tagStart + 1);
        if (!tag.contains(QLatin1StringView("font-size"), Qt::CaseInsensitive)) {
            out.append(tag);
        } else {
            const bool isBodyTag = tag.startsWith(QLatin1StringView("<body"), Qt::CaseInsensitive);
            qsizetype tagPos = 0;
            QRegularExpressionMatchIterator it = kFontSizePtRegex.globalMatchView(tag);
            while (it.hasNext()) {
                const QRegularExpressionMatch match = it.next();
                if (match.capturedStart() > tagPos) {
                    out.append(tag.sliced(tagPos, match.capturedStart() - tagPos));
                }
                bool ok = false;
                const qreal scaledPt = match.capturedView(2).toDouble(&ok);
                if (ok && scaledPt > 0.0) {
                    const qreal logicalPt =
                        isBodyTag
                            ? m_baseFontPointSize
                            : static_cast<qreal>(std::clamp(
                                  qRound(scaledPt * 100.0 / static_cast<qreal>(m_zoomPercent)),
                                  kMinFontPointSize, kMaxFontPointSize));
                    out.append(match.capturedView(1));
                    out.append(QString::number(logicalPt, 'g', 6));
                    out.append(QLatin1StringView("pt"));
                } else {
                    out.append(match.capturedView(0));
                }
                tagPos = match.capturedEnd();
            }
            if (tagPos < tag.size()) {
                out.append(tag.sliced(tagPos));
            }
        }
        cursor = tagEnd + 1;
    }

    return out;
}

int NoteEditor::zoomPercent() const noexcept {
    return m_zoomPercent;
}

void NoteEditor::setZoomPercent(int percent) {
    const int clamped = std::clamp(percent, kMinZoomPercent, kMaxZoomPercent);
    if (clamped == m_zoomPercent) {
        return;
    }
    const int oldZoom = m_zoomPercent;
    m_zoomPercent = clamped;
    {
        const QScopedValueRollback<bool> guard(m_internalFormatUpdate, true);
        applyScaledFont();
        rescaleDocumentFontSizes(oldZoom, m_zoomPercent);
    }
    emit zoomPercentChanged(m_zoomPercent);
    emitFormatStateChanged();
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

void NoteEditor::wheelEvent(QWheelEvent* event) {
    if (event != nullptr && event->modifiers().testFlag(Qt::ControlModifier)) {
        // Market-standard smooth scroll-wheel zoom (5% per standard 120-unit notch, vs 10%
        // buttons).
        constexpr int kWheelStepAngleUnits = 120;
        constexpr int kWheelZoomStepPercent = 5;

        int delta = event->angleDelta().y();
        if (delta == 0) {
            delta = event->pixelDelta().y() * 2;
        }
        if (delta != 0) {
            if ((delta > 0 && m_wheelZoomDelta < 0) || (delta < 0 && m_wheelZoomDelta > 0)) {
                m_wheelZoomDelta = 0;
            }
            m_wheelZoomDelta += delta;
            const int steps = m_wheelZoomDelta / kWheelStepAngleUnits;
            if (steps != 0) {
                m_wheelZoomDelta -= steps * kWheelStepAngleUnits;
                setZoomPercent(m_zoomPercent + (steps * kWheelZoomStepPercent));
            }
        }
        event->accept();
        return;
    }

    QTextEdit::wheelEvent(event);
}

void NoteEditor::applyScaledFont() {
    QFont font = FontRegistry::createFont(m_defaultFontCategory, kDefaultFontPointSize);
    const qreal scaledPointSize = m_baseFontPointSize * (static_cast<qreal>(m_zoomPercent) / 100.0);
    font.setPointSizeF(scaledPointSize);

    if (this->font() != font) {
        setFont(font);
    }
    if (m_noteDocument != nullptr && m_noteDocument->defaultFont() != font) {
        const bool wasModified = m_noteDocument->isModified();
        m_noteDocument->setDefaultFont(font);
        m_noteDocument->setModified(wasModified);
    }
}

void NoteEditor::rescaleDocumentFontSizes(int fromZoomPercent, int toZoomPercent) {
    if (m_noteDocument == nullptr || fromZoomPercent <= 0 || toZoomPercent <= 0) {
        return;
    }

    struct ScaleSpan {
        int start = 0;
        int length = 0;
        int baseSize = kDefaultFontPointSize;
        qreal targetSize = static_cast<qreal>(kDefaultFontPointSize);
    };
    std::vector<ScaleSpan> spans;

    for (QTextBlock block = m_noteDocument->begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment frag = it.fragment();
            if (!frag.isValid()) {
                continue;
            }
            const QTextCharFormat fmt = frag.charFormat();
            int baseSize = 0;
            if (fmt.hasProperty(kBasePointSizeProperty)) {
                baseSize = fmt.intProperty(kBasePointSizeProperty);
            } else if (fmt.fontPointSize() > 0.0) {
                baseSize = std::clamp(
                    qRound(fmt.fontPointSize() * 100.0 / static_cast<qreal>(fromZoomPercent)),
                    kMinFontPointSize, kMaxFontPointSize);
            } else {
                continue;
            }
            const qreal targetSize =
                static_cast<qreal>(baseSize) * (static_cast<qreal>(toZoomPercent) / 100.0);
            spans.push_back(ScaleSpan{frag.position(), frag.length(), baseSize, targetSize});
        }
    }

    const bool wasModified = m_noteDocument->isModified();
    if (!spans.empty()) {
        const QTextCursor savedCursor = textCursor();
        const int savedAnchor = savedCursor.anchor();
        const int savedPos = savedCursor.position();

        const bool noHistoryYet = (m_noteDocument->availableUndoSteps() == 0 &&
                                   m_noteDocument->availableRedoSteps() == 0);
        const bool wasUndoEnabled = m_noteDocument->isUndoRedoEnabled();

        if (noHistoryYet) {
            m_noteDocument->setUndoRedoEnabled(false);
            QTextCursor editCursor(m_noteDocument);
            editCursor.beginEditBlock();
            for (const ScaleSpan& span : spans) {
                editCursor.setPosition(span.start);
                editCursor.setPosition(span.start + span.length, QTextCursor::KeepAnchor);
                QTextCharFormat fmt;
                fmt.setFontPointSize(span.targetSize);
                fmt.setProperty(kBasePointSizeProperty, span.baseSize);
                editCursor.mergeCharFormat(fmt);
            }
            editCursor.endEditBlock();
            m_noteDocument->setUndoRedoEnabled(wasUndoEnabled);
        } else {
            QTextCursor editCursor(m_noteDocument);
            editCursor.joinPreviousEditBlock();
            for (const ScaleSpan& span : spans) {
                editCursor.setPosition(span.start);
                editCursor.setPosition(span.start + span.length, QTextCursor::KeepAnchor);
                QTextCharFormat fmt;
                fmt.setFontPointSize(span.targetSize);
                fmt.setProperty(kBasePointSizeProperty, span.baseSize);
                editCursor.mergeCharFormat(fmt);
            }
            editCursor.endEditBlock();
        }

        QTextCursor restoredCursor(m_noteDocument);
        restoredCursor.setPosition(savedAnchor);
        restoredCursor.setPosition(savedPos, QTextCursor::KeepAnchor);
        setTextCursor(restoredCursor);
    }

    // Keep the typing char format in sync with the new zoom level when it carries an explicit size.
    const QTextCharFormat curFmt = currentCharFormat();
    if (curFmt.hasProperty(kBasePointSizeProperty) || curFmt.fontPointSize() > 0.0) {
        const int baseSize = curFmt.hasProperty(kBasePointSizeProperty)
                                 ? curFmt.intProperty(kBasePointSizeProperty)
                                 : std::clamp(qRound(curFmt.fontPointSize() * 100.0 /
                                                     static_cast<qreal>(fromZoomPercent)),
                                              kMinFontPointSize, kMaxFontPointSize);
        QTextCharFormat updatedFmt;
        updatedFmt.setProperty(kBasePointSizeProperty, baseSize);
        updatedFmt.setFontPointSize(static_cast<qreal>(baseSize) *
                                    (static_cast<qreal>(toZoomPercent) / 100.0));
        mergeCurrentCharFormat(updatedFmt);
    }

    m_noteDocument->setAppliedZoomPercent(toZoomPercent);
    m_noteDocument->setModified(wasModified);
}

} // namespace ste
