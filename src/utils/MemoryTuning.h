#pragma once

namespace ste {

// Maximum number of glibc malloc arenas to cap multi-thread fragmentation (NFR-12, NFR-17).
inline constexpr int kAllocatorMaxArenas = 2;

// Fixed glibc mmap threshold (128 KiB) to disable dynamic ramp-up so large transient
// allocations (QImage bitmaps, libwebp buffers, medium HTML snapshots) return to the OS via
// munmap() on free().
inline constexpr int kAllocatorMmapThresholdBytes = 128 * 1024;

// Environment variable that disables configureProcessAllocator() when set to a truthy value
// (non-empty and not "0") for A/B allocator benchmarking.
inline constexpr const char* kDisableAllocatorTuningEnvVar = "STE_DISABLE_ALLOCATOR_TUNING";

// Returns true when built with AddressSanitizer enabled.
constexpr bool isAddressSanitizerBuild() noexcept {
#if defined(__SANITIZE_ADDRESS__)
    return true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
    return true;
#else
    return false;
#endif
#else
    return false;
#endif
}

// Configures process-wide glibc malloc arena count and mmap threshold.
// Must be called at startup before QApplication or worker threads are created.
// No-op (returns false) on non-glibc platforms, under ASan, or when STE_DISABLE_ALLOCATOR_TUNING
// is set to a truthy value (non-empty and not "0").
bool configureProcessAllocator() noexcept;

// Requests glibc to return free heap pages at the top of arenas back to the OS via
// malloc_trim(0). Intended strictly for quiescent transitions (window minimize hibernation,
// vault close / lock session, spell-checker dictionary unload) — never on keystrokes or hot paths.
// No-op (returns false) on non-glibc platforms or under ASan.
bool trimProcessHeap() noexcept;

} // namespace ste
