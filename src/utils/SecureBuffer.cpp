#include "utils/SecureBuffer.h"

#include <openssl/crypto.h>

#include <cstring>
#include <utility>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__unix__) || defined(__APPLE__)
#include <sys/mman.h>
#endif

namespace ste {

SecureBuffer::SecureBuffer(std::size_t capacity) {
    if (capacity > 0) {
        m_storage.resize(capacity, '\0');
        lockMemory();
    }
}

SecureBuffer::~SecureBuffer() {
    wipeAndRelease();
}

SecureBuffer::SecureBuffer(SecureBuffer&& other) noexcept
    : m_storage(std::move(other.m_storage)), m_length(std::exchange(other.m_length, 0)),
      m_locked(std::exchange(other.m_locked, false)) {
}

SecureBuffer& SecureBuffer::operator=(SecureBuffer&& other) noexcept {
    if (this != &other) {
        wipeAndRelease();
        m_storage = std::move(other.m_storage);
        m_length = std::exchange(other.m_length, 0);
        m_locked = std::exchange(other.m_locked, false);
    }
    return *this;
}

void SecureBuffer::assign(std::string_view utf8) {
    clear();
    if (utf8.empty()) {
        return;
    }

    if (utf8.size() > m_storage.size()) {
        unlockMemory();
        m_storage.assign(utf8.size(), '\0');
        lockMemory();
    }

    std::memcpy(m_storage.data(), utf8.data(), utf8.size());
    m_length = utf8.size();
}

std::span<const char> SecureBuffer::view() const noexcept {
    if (m_length == 0) {
        return {};
    }
    return {m_storage.data(), m_length};
}

void SecureBuffer::clear() noexcept {
    if (!m_storage.empty()) {
        OPENSSL_cleanse(m_storage.data(), m_storage.size());
    }
    m_length = 0;
}

void SecureBuffer::lockMemory() noexcept {
    if (m_locked || m_storage.empty()) {
        return;
    }
#if defined(_WIN32)
    if (::VirtualLock(m_storage.data(), m_storage.size()) != 0) {
        m_locked = true;
    }
#elif defined(__unix__) || defined(__APPLE__)
    if (::mlock(m_storage.data(), m_storage.size()) == 0) {
        m_locked = true;
    }
#endif
}

void SecureBuffer::unlockMemory() noexcept {
    if (!m_locked || m_storage.empty()) {
        return;
    }
#if defined(_WIN32)
    ::VirtualUnlock(m_storage.data(), m_storage.size());
#elif defined(__unix__) || defined(__APPLE__)
    ::munlock(m_storage.data(), m_storage.size());
#endif
    m_locked = false;
}

void SecureBuffer::wipeAndRelease() noexcept {
    if (!m_storage.empty()) {
        OPENSSL_cleanse(m_storage.data(), m_storage.size());
        unlockMemory();
        m_storage.clear();
        m_storage.shrink_to_fit();
    }
    m_length = 0;
}

} // namespace ste
