#pragma once

#include "utils/Types.h"

#include <cstddef>
#include <optional>

namespace ste {

class NoteCache {
public:
    explicit NoteCache(std::size_t maxBytes = 15 * 1024 * 1024, std::size_t maxPages = 10);

    std::optional<NodeContent> get(NodeId id);
    void put(const NodeContent& content);
    void invalidate(NodeId id);
    void clear();
};

} // namespace ste
