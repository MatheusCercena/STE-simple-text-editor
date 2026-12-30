#pragma once

#include "utils/Types.h"

#include <QColor>
#include <QString>

#include <memory>

class QTextDocument;

namespace ste {

class PdfExporter {
public:
    // Clones document, converts palette to white background + legible dark text, and exports.
    static Result<bool> exportNodeToPdf(const QTextDocument& sourceDoc, const QString& outputPath);

    // Produces a standalone printable clone of sourceDoc adapted for white paper without mutating
    // sourceDoc. Exposed for deterministic verification in unit tests.
    static std::unique_ptr<QTextDocument> prepareDocumentForPdf(const QTextDocument& sourceDoc);

    // Converts a foreground text color to a legible dark tone on a white background (FR-27).
    static QColor adaptTextColorForWhiteBackground(const QColor& color);

    // Converts a highlight/background color so dark text remains legible on a white background.
    static QColor adaptHighlightColorForWhiteBackground(const QColor& color);
};

} // namespace ste
