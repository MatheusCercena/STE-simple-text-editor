#pragma once

#include "utils/Types.h"

#include <vector>

class QTextDocument;

namespace ste {

class HeadingIndex {
public:
    void rebuildFromDocument(const QTextDocument& doc);
    void clear() noexcept;
    const std::vector<HeadingEntry>& entries() const noexcept;
    bool empty() const noexcept;

private:
    std::vector<HeadingEntry> m_entries;
};

} // namespace ste
