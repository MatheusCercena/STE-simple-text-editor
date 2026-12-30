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
    NodeId id = 0;
    std::optional<NodeId> parentId;
    int sortOrder = 0;
    QString title;
    bool isDeleted = false;
    std::int64_t deletedAt = 0;
};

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

} // namespace ste
