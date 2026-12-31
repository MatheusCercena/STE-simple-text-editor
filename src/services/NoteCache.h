#pragma once

#include "utils/Types.h"

#include <QByteArray>

#include <cstddef>
#include <list>
#include <optional>
#include <unordered_map>

namespace ste {

// Bounded LRU cache for decrypted note contents (DATA_MODEL.md §4).
// Enforces both a maximum page count and a maximum byte budget (whichever is reached first).
class NoteCache {
public:
    static constexpr std::size_t kDefaultMaxBytes = 15 * 1024 * 1024;
    static constexpr std::size_t kDefaultMaxPages = 10;

    explicit NoteCache(std::size_t maxBytes = kDefaultMaxBytes,
                       std::size_t maxPages = kDefaultMaxPages);

    std::optional<NodeContent> get(NodeId id);
    void put(const NodeContent& content);
    void invalidate(NodeId id);
    void clear();

    [[nodiscard]] bool contains(NodeId id) const noexcept;
    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] std::size_t totalBytes() const noexcept;
    [[nodiscard]] std::size_t maxBytes() const noexcept;
    [[nodiscard]] std::size_t maxPages() const noexcept;

    [[nodiscard]] static std::size_t estimateBytes(const NodeContent& content) noexcept;

private:
    struct Entry {
        NodeId nodeId = 0;
        QByteArray htmlUtf8;
        QByteArray plainTextUtf8;
        std::size_t bytes = 0;
    };

    std::size_t m_maxBytes;
    std::size_t m_maxPages;
    std::size_t m_totalBytes = 0;
    std::list<Entry> m_lru; // front = most recently used, back = least recently used
    std::unordered_map<NodeId, std::list<Entry>::iterator> m_index;
};

} // namespace ste
