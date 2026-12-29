#pragma once

#include <QString>

namespace ste {

// Offline HTML sanitizer for optional rich-text paste (FR-15, NFR-18).
// Keeps only safe formatting tags supported by NoteEditor and db://img/... image
// sources while stripping scripts, embedded/external content, event handlers,
// external CSS/URLs, and styles incompatible with the #000000 pure-black theme.
class HtmlSanitizer {
public:
    static QString sanitize(const QString& rawHtml);
};

} // namespace ste
