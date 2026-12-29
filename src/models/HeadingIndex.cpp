#include "models/HeadingIndex.h"

#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextDocument>

namespace ste {

void HeadingIndex::rebuildFromDocument(const QTextDocument& doc) {
    m_entries.clear();

    for (QTextBlock block = doc.begin(); block.isValid(); block = block.next()) {
        const int level = block.blockFormat().headingLevel();
        if (level < 1 || level > 3) {
            continue;
        }

        const QString text = block.text().trimmed();
        if (text.isEmpty()) {
            continue;
        }

        m_entries.push_back(HeadingEntry{
            .blockNumber = block.blockNumber(),
            .level = level,
            .text = text,
        });
    }
}

void HeadingIndex::clear() noexcept {
    m_entries.clear();
}

const std::vector<HeadingEntry>& HeadingIndex::entries() const noexcept {
    return m_entries;
}

bool HeadingIndex::empty() const noexcept {
    return m_entries.empty();
}

} // namespace ste
