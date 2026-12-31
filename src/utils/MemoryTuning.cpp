#include "utils/MemoryTuning.h"

#include <cstdlib>
#include <string_view>

#if defined(__GLIBC__)
#include <malloc.h>
#elif defined(_WIN32)
#include <malloc.h>
#include <windows.h>
#endif

namespace ste {

namespace {

bool isTruthyEnvVar(const char* name) noexcept {
    const char* raw = std::getenv(name);
    if (raw == nullptr || raw[0] == '\0') {
        return false;
    }
    return std::string_view(raw) != "0";
}

} // namespace

bool configureProcessAllocator() noexcept {
#if defined(__GLIBC__)
    if constexpr (isAddressSanitizerBuild()) {
        return false;
    } else {
        if (isTruthyEnvVar(kDisableAllocatorTuningEnvVar)) {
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
#elif defined(_WIN32)
    if constexpr (isAddressSanitizerBuild()) {
        return false;
    } else {
        const bool crtTrimmed = ::_heapmin() == 0;
        const bool winCompacted = ::HeapCompact(::GetProcessHeap(), 0) != 0;
        return crtTrimmed || winCompacted;
    }
#else
    return false;
#endif
}

} // namespace ste
