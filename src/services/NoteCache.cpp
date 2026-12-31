#include "services/NoteCache.h"

#include <QStringView>

#include <utility>

namespace ste {

namespace {

std::size_t utf8EncodedByteCount(QStringView text) noexcept {
    std::size_t bytes = 0;
    const qsizetype len = text.size();
    for (qsizetype i = 0; i < len; ++i) {
        const char16_t u = text[i].unicode();
        if (u <= 0x007Fu) {
            bytes += 1;
        } else if (u <= 0x07FFu) {
            bytes += 2;
        } else if (u >= 0xD800u && u <= 0xDBFFu && (i + 1) < len) {
            const char16_t low = text[i + 1].unicode();
            if (low >= 0xDC00u && low <= 0xDFFFu) {
                bytes += 4;
                ++i;
            } else {
                bytes += 3;
            }
        } else {
            bytes += 3;
        }
    }
    return bytes;
}

} // namespace

NoteCache::NoteCache(std::size_t maxBytes, std::size_t maxPages)
    : m_maxBytes(maxBytes), m_maxPages(maxPages) {
}

std::optional<NodeContent> NoteCache::get(NodeId id) {
    const auto it = m_index.find(id);
    if (it == m_index.end()) {
        return std::nullopt;
    }

    m_lru.splice(m_lru.begin(), m_lru, it->second);
    const Entry& entry = *it->second;
    return NodeContent{
        .nodeId = entry.nodeId,
        .html = QString::fromUtf8(entry.htmlUtf8),
        .plainText = QString::fromUtf8(entry.plainTextUtf8),
    };
}

void NoteCache::put(const NodeContent& content) {
    invalidate(content.nodeId);

    QByteArray htmlUtf8 = content.html.toUtf8();
    QByteArray plainTextUtf8 = content.plainText.toUtf8();
    htmlUtf8.squeeze();
    plainTextUtf8.squeeze();

    const std::size_t entryBytes =
        static_cast<std::size_t>(htmlUtf8.size()) + static_cast<std::size_t>(plainTextUtf8.size());
    if (m_maxPages == 0 || entryBytes > m_maxBytes) {
        return;
    }

    while (!m_lru.empty() &&
           (m_lru.size() >= m_maxPages || m_totalBytes + entryBytes > m_maxBytes)) {
        const auto& victim = m_lru.back();
        m_totalBytes -= victim.bytes;
        m_index.erase(victim.nodeId);
        m_lru.pop_back();
    }

    m_lru.push_front(Entry{
        .nodeId = content.nodeId,
        .htmlUtf8 = std::move(htmlUtf8),
        .plainTextUtf8 = std::move(plainTextUtf8),
        .bytes = entryBytes,
    });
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
    return utf8EncodedByteCount(content.html) + utf8EncodedByteCount(content.plainText);
}

} // namespace ste
