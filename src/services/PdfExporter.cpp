#include "services/PdfExporter.h"

#include <QAbstractTextDocumentLayout>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMarginsF>
#include <QPageLayout>
#include <QPageSize>
#include <QPdfWriter>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFragment>
#include <QTextFrame>
#include <QTextFrameFormat>
#include <QTextImageFormat>
#include <QUrl>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace ste {

namespace {

constexpr int kPdfResolutionDpi = 96;
constexpr double kPdfMarginMm = 25.0; // 2.5 cm on each side
constexpr double kMaxTextLuminanceOnWhite = 0.18;
constexpr double kMinHighlightLuminanceOnWhite = 0.65;
// A4 width (210 mm) - 2 * 25 mm margins = 160 mm (~604 px at 96 DPI).
constexpr double kMaxInlineImageWidthPx = 600.0;

double linearizeChannel(double c) noexcept {
    if (c <= 0.03928) {
        return c / 12.92;
    }
    return std::pow((c + 0.055) / 1.055, 2.4);
}

double relativeLuminance(const QColor& color) noexcept {
    const double r = linearizeChannel(static_cast<double>(color.redF()));
    const double g = linearizeChannel(static_cast<double>(color.greenF()));
    const double b = linearizeChannel(static_cast<double>(color.blueF()));
    return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

QColor defaultDarkTextColor() noexcept {
    return QColor(0x1A, 0x1A, 0x1A);
}

} // namespace

QColor PdfExporter::adaptTextColorForWhiteBackground(const QColor& color) {
    if (!color.isValid() || color.alpha() == 0) {
        return defaultDarkTextColor();
    }

    if (relativeLuminance(color) <= kMaxTextLuminanceOnWhite) {
        return color;
    }

    const float hue = color.hslHueF();
    const float sat = color.hslSaturationF();
    const float light = color.lightnessF();

    // Neutral light grays / whites become crisp dark charcoal on white paper.
    if (hue < 0.0f || sat < 0.12f) {
        if (light >= 0.75f) {
            return defaultDarkTextColor();
        }
        QColor neutral = QColor::fromHslF(0.0f, 0.0f, 0.22f, color.alphaF());
        return neutral;
    }

    // Preserve hue and legible saturation while binary-searching HSL lightness down until
    // WCAG relative luminance reaches at least ~4.5:1 contrast against white.
    const float targetSat = std::clamp(std::max(sat, 0.55f), 0.0f, 1.0f);
    float lo = 0.06f;
    float hi = std::clamp(light, lo, 0.95f);
    for (int i = 0; i < 14; ++i) {
        const float mid = 0.5f * (lo + hi);
        const QColor candidate = QColor::fromHslF(hue, targetSat, mid, color.alphaF());
        if (relativeLuminance(candidate) <= kMaxTextLuminanceOnWhite) {
            lo = mid;
        } else {
            hi = mid;
        }
    }

    return QColor::fromHslF(hue, targetSat, lo, color.alphaF());
}

QColor PdfExporter::adaptHighlightColorForWhiteBackground(const QColor& color) {
    if (!color.isValid() || color.alpha() == 0) {
        return QColor{};
    }

    if (relativeLuminance(color) >= kMinHighlightLuminanceOnWhite) {
        return color;
    }

    const float hue = color.hslHueF();
    const float sat = color.hslSaturationF();
    if (hue < 0.0f || sat < 0.10f) {
        return QColor(0xE8, 0xE8, 0xE8, color.alpha());
    }

    // Convert dark-theme highlight tones into soft pastel tints that keep dark text legible.
    const float pastelSat = std::clamp(sat, 0.25f, 0.70f);
    return QColor::fromHslF(hue, pastelSat, 0.87f, color.alphaF());
}

std::unique_ptr<QTextDocument> PdfExporter::prepareDocumentForPdf(const QTextDocument& sourceDoc) {
    std::unique_ptr<QTextDocument> cloned(sourceDoc.clone());
    if (!cloned) {
        return nullptr;
    }

    cloned->setDefaultFont(sourceDoc.defaultFont());
    cloned->setDefaultStyleSheet(
        QStringLiteral("body { color: #1a1a1a; background-color: #ffffff; }"));

    // Copy any image resources referenced by the source document (including NoteDocument dynamic
    // db://img/... resources that may not reside in QTextDocument's internal cachedResources).
    for (QTextBlock srcBlock = sourceDoc.begin(); srcBlock.isValid(); srcBlock = srcBlock.next()) {
        for (QTextBlock::iterator it = srcBlock.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid()) {
                continue;
            }
            const QTextCharFormat fmt = fragment.charFormat();
            if (!fmt.isImageFormat()) {
                continue;
            }
            const QTextImageFormat imgFmt = fmt.toImageFormat();
            const QUrl url(imgFmt.name());
            if (!url.isValid()) {
                continue;
            }
            const QVariant res = sourceDoc.resource(QTextDocument::ImageResource, url);
            if (!res.isNull()) {
                cloned->addResource(QTextDocument::ImageResource, url, res);
            }
        }
    }

    QTextCursor cursor(cloned.get());
    cursor.beginEditBlock();

    for (QTextBlock block = cloned->begin(); block.isValid(); block = block.next()) {
        // Ensure block background is white/transparent and block-level char format (used by list
        // markers) has legible dark foreground text.
        QTextBlockFormat blockFmt = block.blockFormat();
        if (blockFmt.hasProperty(QTextFormat::BackgroundBrush)) {
            const QBrush bgBrush = blockFmt.background();
            if (bgBrush.style() != Qt::NoBrush) {
                const QColor adaptedBg = adaptHighlightColorForWhiteBackground(bgBrush.color());
                if (adaptedBg.isValid()) {
                    blockFmt.setBackground(adaptedBg);
                } else {
                    blockFmt.clearBackground();
                }
                cursor.setPosition(block.position());
                cursor.setBlockFormat(blockFmt);
            }
        }

        QTextCharFormat blockCharFmt = block.charFormat();
        const QColor blockFg = blockCharFmt.hasProperty(QTextFormat::ForegroundBrush) &&
                                       blockCharFmt.foreground().style() != Qt::NoBrush
                                   ? blockCharFmt.foreground().color()
                                   : QColor{};
        blockCharFmt.setForeground(adaptTextColorForWhiteBackground(blockFg));
        cursor.setPosition(block.position());
        cursor.setBlockCharFormat(blockCharFmt);

        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid() || fragment.length() <= 0) {
                continue;
            }

            QTextCharFormat fmt = fragment.charFormat();
            if (fmt.isImageFormat()) {
                QTextImageFormat imgFmt = fmt.toImageFormat();
                if (imgFmt.width() > kMaxInlineImageWidthPx && imgFmt.width() > 0.0) {
                    const double scale = kMaxInlineImageWidthPx / imgFmt.width();
                    imgFmt.setWidth(kMaxInlineImageWidthPx);
                    if (imgFmt.height() > 0.0) {
                        imgFmt.setHeight(imgFmt.height() * scale);
                    }
                    cursor.setPosition(fragment.position());
                    cursor.setPosition(fragment.position() + fragment.length(),
                                       QTextCursor::KeepAnchor);
                    cursor.setCharFormat(imgFmt);
                }
                continue;
            }

            const QColor fgColor = fmt.hasProperty(QTextFormat::ForegroundBrush) &&
                                           fmt.foreground().style() != Qt::NoBrush
                                       ? fmt.foreground().color()
                                       : QColor{};
            fmt.setForeground(adaptTextColorForWhiteBackground(fgColor));

            if (fmt.hasProperty(QTextFormat::BackgroundBrush) &&
                fmt.background().style() != Qt::NoBrush) {
                const QColor adaptedHighlight =
                    adaptHighlightColorForWhiteBackground(fmt.background().color());
                if (adaptedHighlight.isValid()) {
                    fmt.setBackground(adaptedHighlight);
                } else {
                    fmt.clearBackground();
                }
            }

            cursor.setPosition(fragment.position());
            cursor.setPosition(fragment.position() + fragment.length(), QTextCursor::KeepAnchor);
            cursor.setCharFormat(fmt);
        }
    }

    cursor.endEditBlock();
    return cloned;
}

Result<bool> PdfExporter::exportNodeToPdf(const QTextDocument& sourceDoc,
                                          const QString& outputPath) {
    if (outputPath.trimmed().isEmpty()) {
        return {std::nullopt, QStringLiteral("PDF export path cannot be empty.")};
    }

    const QFileInfo outInfo(outputPath);
    const QDir parentDir = outInfo.absoluteDir();
    if (!parentDir.exists()) {
        return {std::nullopt,
                QStringLiteral("Destination directory does not exist: ") + parentDir.path()};
    }

    std::unique_ptr<QTextDocument> printableDoc = prepareDocumentForPdf(sourceDoc);
    if (!printableDoc) {
        return {std::nullopt, QStringLiteral("Failed to clone document for PDF export.")};
    }

    const QString tmpPath = outputPath + QStringLiteral(".tmp");
    QFile::remove(tmpPath);

    {
        QPdfWriter writer(tmpPath);
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setPageOrientation(QPageLayout::Portrait);
        writer.setPageMargins(QMarginsF(kPdfMarginMm, kPdfMarginMm, kPdfMarginMm, kPdfMarginMm),
                              QPageLayout::Millimeter);
        writer.setResolution(kPdfResolutionDpi);

        // Bind layout to the PDF writer and set an explicit pageSize + zero internal document/root
        // frame margins so QTextDocument::print() does not add Qt's extra ~2 cm fallback margin
        // on top of the QPdfWriter page margins.
        printableDoc->documentLayout()->setPaintDevice(&writer);
        printableDoc->setDocumentMargin(0.0);
        if (QTextFrame* rootFrame = printableDoc->rootFrame(); rootFrame != nullptr) {
            QTextFrameFormat rootFmt = rootFrame->frameFormat();
            rootFmt.setMargin(0.0);
            rootFrame->setFrameFormat(rootFmt);
        }
        const QSizeF printableSize =
            QSizeF(writer.pageLayout().paintRectPixels(kPdfResolutionDpi).size());
        printableDoc->setPageSize(printableSize);

        printableDoc->print(&writer);
    }

    QFile verifyFile(tmpPath);
    if (!verifyFile.exists() || verifyFile.size() <= 0 || !verifyFile.open(QIODevice::ReadOnly)) {
        QFile::remove(tmpPath);
        return {std::nullopt, QStringLiteral("Failed to write PDF file to: ") + outputPath};
    }
    const QByteArray header = verifyFile.read(5);
    verifyFile.close();

    if (header != "%PDF-") {
        QFile::remove(tmpPath);
        return {std::nullopt, QStringLiteral("Generated PDF output is invalid.")};
    }

    const QByteArray tmpNative = QFile::encodeName(tmpPath);
    const QByteArray outNative = QFile::encodeName(outputPath);
    if (::rename(tmpNative.constData(), outNative.constData()) != 0) {
        const int err = errno;
        QFile::remove(tmpPath);
        return {std::nullopt, QStringLiteral("Failed to finalize PDF export: ") +
                                  QString::fromLocal8Bit(std::strerror(err))};
    }

    return {true, QString{}};
}

} // namespace ste
