#include "services/NoteCache.h"

namespace ste {

NoteCache::NoteCache(std::size_t maxBytes, std::size_t maxPages)
    : m_maxBytes(maxBytes), m_maxPages(maxPages) {
}

std::optional<NodeContent> NoteCache::get(NodeId id) {
    const auto it = m_index.find(id);
    if (it == m_index.end()) {
        return std::nullopt;
    }

    m_lru.splice(m_lru.begin(), m_lru, it->second);
    return it->second->content;
}

void NoteCache::put(const NodeContent& content) {
    invalidate(content.nodeId);

    const std::size_t entryBytes = estimateBytes(content);
    if (m_maxPages == 0 || entryBytes > m_maxBytes) {
        return;
    }

    while (!m_lru.empty() &&
           (m_lru.size() >= m_maxPages || m_totalBytes + entryBytes > m_maxBytes)) {
        const auto& victim = m_lru.back();
        m_totalBytes -= victim.bytes;
        m_index.erase(victim.content.nodeId);
        m_lru.pop_back();
    }

    m_lru.push_front(Entry{content, entryBytes});
    m_index.emplace(content.nodeId, m_lru.begin());
    m_totalBytes += entryBytes;
}

void NoteCache::invalidate(NodeId id) {
    const auto it = m_index.find(id);
    if (it == m_index.end()) {
        return;
    }

    m_totalBytes -= it->second->bytes;
    m_lru.erase(it->second);
    m_index.erase(it);
}

void NoteCache::clear() {
    m_lru.clear();
    m_index.clear();
    m_totalBytes = 0;
}

bool NoteCache::contains(NodeId id) const noexcept {
    return m_index.find(id) != m_index.end();
}

std::size_t NoteCache::size() const noexcept {
    return m_lru.size();
}

std::size_t NoteCache::totalBytes() const noexcept {
    return m_totalBytes;
}

std::size_t NoteCache::maxBytes() const noexcept {
    return m_maxBytes;
}

std::size_t NoteCache::maxPages() const noexcept {
    return m_maxPages;
}

std::size_t NoteCache::estimateBytes(const NodeContent& content) noexcept {
    const auto htmlChars = static_cast<std::size_t>(content.html.size());
    const auto plainChars = static_cast<std::size_t>(content.plainText.size());
    return (htmlChars + plainChars) * sizeof(char16_t);
}

} // namespace ste
