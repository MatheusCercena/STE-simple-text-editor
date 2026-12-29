#pragma once

#include "utils/Types.h"

#include <QString>

class QTextDocument;

namespace ste {

class PdfExporter {
public:
    // Clones document, converts palette to white background + legible dark text, and exports.
    static Result<bool> exportNodeToPdf(const QTextDocument& sourceDoc, const QString& outputPath);
};

} // namespace ste
