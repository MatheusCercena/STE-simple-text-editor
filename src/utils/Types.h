#pragma once

#include <QByteArray>
#include <QString>

#include <cstdint>
#include <optional>

namespace ste {

using NodeId = std::int64_t;
using ImageId = std::int64_t;

template <typename T> struct Result {
    std::optional<T> value;
    QString error;

    bool ok() const noexcept { return value.has_value(); }
};

struct NodeMeta {
    QString title;
    std::optional<NodeId> parentId;
    NodeId id = 0;
    std::int64_t deletedAt = 0;
    int sortOrder = 0;
    bool isDeleted = false;
};
static_assert(sizeof(NodeMeta) <= 64);

struct NodeContent {
    NodeId nodeId = 0;
    QString html;
    QString plainText;
};

struct HeadingEntry {
    int blockNumber = 0;
    int level = 1; // 1 = H1, 2 = H2, 3 = H3
    QString text;
};

struct EncodedImage {
    QByteArray webpBlob;
    QByteArray sha256;
    int width = 0;
    int height = 0;
};

struct SearchHit {
    NodeId nodeId = 0;
    QString title;
    QString snippet;
    int matchCount = 0;
};

// Default paste behavior for external rich content (FR-15).
enum class PasteMode {
    PlainText = 0, // Safe default: strips HTML formatting and embedded HTML images.
    RichText = 1,  // Inserts sanitized HTML (and offline data:/local images) automatically.
    Prompt = 2,    // Asks before pasting rich formatting and offline images.
};

} // namespace ste
