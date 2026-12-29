#pragma once

#include <cstddef>
#include <span>
#include <string_view>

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
};

} // namespace ste
