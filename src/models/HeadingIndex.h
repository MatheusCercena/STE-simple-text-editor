#pragma once

#include "utils/Types.h"

#include <vector>

class QTextDocument;

namespace ste {

class HeadingIndex {
public:
    void rebuildFromDocument(const QTextDocument& doc);
    const std::vector<HeadingEntry>& entries() const noexcept;
    bool empty() const noexcept;
};

} // namespace ste
