#pragma once

#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

namespace ste {

// RAII buffer for sensitive data (passphrases/keys).
// Calls OPENSSL_cleanse() and munlock() on destruction (NFR-16).
class SecureBuffer {
public:
    explicit SecureBuffer(std::size_t capacity = 0);
    ~SecureBuffer();

    SecureBuffer(const SecureBuffer&) = delete;
    SecureBuffer& operator=(const SecureBuffer&) = delete;
    SecureBuffer(SecureBuffer&& other) noexcept;
    SecureBuffer& operator=(SecureBuffer&& other) noexcept;

    void assign(std::string_view utf8);
    std::span<const char> view() const noexcept;
    void clear() noexcept;

private:
    void lockMemory() noexcept;
    void unlockMemory() noexcept;
    void wipeAndRelease() noexcept;

    std::vector<char> m_storage;
    std::size_t m_length = 0;
    bool m_locked = false;
};

} // namespace ste
