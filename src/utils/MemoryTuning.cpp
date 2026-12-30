#include "utils/MemoryTuning.h"

#include <cstdlib>

#if defined(__GLIBC__)
#include <malloc.h>
#endif

namespace ste {

bool configureProcessAllocator() noexcept {
#if defined(__GLIBC__)
    if constexpr (isAddressSanitizerBuild()) {
        return false;
    } else {
        if (std::getenv(kUnboundedArenasEnvVar) != nullptr) {
            return false;
        }
        const int arenaOk = ::mallopt(M_ARENA_MAX, kAllocatorMaxArenas);
        const int mmapOk = ::mallopt(M_MMAP_THRESHOLD, kAllocatorMmapThresholdBytes);
        return arenaOk == 1 && mmapOk == 1;
    }
#else
    return false;
#endif
}

bool trimProcessHeap() noexcept {
#if defined(__GLIBC__)
    if constexpr (isAddressSanitizerBuild()) {
        return false;
    } else {
        return ::malloc_trim(0) != 0;
    }
#else
    return false;
#endif
}

} // namespace ste
