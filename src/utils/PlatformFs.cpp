#include "utils/PlatformFs.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <aclapi.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace ste::platform_fs {

namespace {

constexpr std::size_t kCopyBufferBytes = 64 * 1024;

#if defined(_WIN32)

struct ScopedWinHandle {
    HANDLE handle = INVALID_HANDLE_VALUE;

    explicit ScopedWinHandle(HANDLE h = INVALID_HANDLE_VALUE) noexcept : handle(h) {}
    ~ScopedWinHandle() noexcept { close(); }

    ScopedWinHandle(const ScopedWinHandle&) = delete;
    ScopedWinHandle& operator=(const ScopedWinHandle&) = delete;

    [[nodiscard]] bool valid() const noexcept {
        return handle != INVALID_HANDLE_VALUE && handle != nullptr;
    }

    void close() noexcept {
        if (valid()) {
            ::CloseHandle(handle);
            handle = INVALID_HANDLE_VALUE;
        }
    }
};

std::wstring toNativeWidePath(const QString& path) {
    return QDir::toNativeSeparators(path).toStdWString();
}

QString formatWin32Error(DWORD code) {
    LPWSTR rawMsg = nullptr;
    const DWORD flags =
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    const DWORD length =
        ::FormatMessageW(flags, nullptr, code, 0, reinterpret_cast<LPWSTR>(&rawMsg), 0, nullptr);
    if (length == 0 || rawMsg == nullptr) {
        return QStringLiteral("Windows error %1").arg(static_cast<unsigned long>(code));
    }
    QString message = QString::fromWCharArray(rawMsg, static_cast<int>(length)).trimmed();
    ::LocalFree(rawMsg);
    return message;
}

bool fetchCurrentUserSid(std::vector<std::byte>& tokenBuffer, PSID& outSid) {
    outSid = nullptr;
    HANDLE rawToken = nullptr;
    if (::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &rawToken) == 0) {
        return false;
    }
    ScopedWinHandle token(rawToken);

    DWORD requiredSize = 0;
    ::GetTokenInformation(token.handle, TokenUser, nullptr, 0, &requiredSize);
    if (requiredSize == 0) {
        return false;
    }

    tokenBuffer.resize(requiredSize);
    if (::GetTokenInformation(token.handle, TokenUser, tokenBuffer.data(), requiredSize,
                              &requiredSize) == 0) {
        return false;
    }

    const auto* tokenUser = reinterpret_cast<const TOKEN_USER*>(tokenBuffer.data());
    if (tokenUser == nullptr || tokenUser->User.Sid == nullptr) {
        return false;
    }
    outSid = tokenUser->User.Sid;
    return true;
}

#else

struct ScopedFd {
    int fd = -1;

    explicit ScopedFd(int descriptor = -1) noexcept : fd(descriptor) {}
    ~ScopedFd() noexcept { close(); }

    ScopedFd(const ScopedFd&) = delete;
    ScopedFd& operator=(const ScopedFd&) = delete;

    void close() noexcept {
        if (fd >= 0) {
            ::close(fd);
            fd = -1;
        }
    }
};

QString formatErrno(int err) {
    return QString::fromLocal8Bit(std::strerror(err));
}

#endif

} // namespace

Result<bool> atomicReplaceFile(const QString& srcPath, const QString& dstPath) {
    if (srcPath.trimmed().isEmpty() || dstPath.trimmed().isEmpty()) {
        return {std::nullopt, QStringLiteral("Source and destination paths must not be empty.")};
    }

#if defined(_WIN32)
    const std::wstring srcW = toNativeWidePath(srcPath);
    const std::wstring dstW = toNativeWidePath(dstPath);
    if (::MoveFileExW(srcW.c_str(), dstW.c_str(),
                      MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0) {
        const DWORD err = ::GetLastError();
        return {std::nullopt, formatWin32Error(err)};
    }
    return {true, {}};
#else
    const QByteArray srcNative = QFile::encodeName(srcPath);
    const QByteArray dstNative = QFile::encodeName(dstPath);
    if (::rename(srcNative.constData(), dstNative.constData()) != 0) {
        return {std::nullopt, formatErrno(errno)};
    }
    return {true, {}};
#endif
}

Result<bool> syncFile(const QString& filePath) {
    if (filePath.trimmed().isEmpty()) {
        return {std::nullopt, QStringLiteral("File path to sync must not be empty.")};
    }

#if defined(_WIN32)
    const std::wstring pathW = toNativeWidePath(filePath);
    ScopedWinHandle handle(::CreateFileW(pathW.c_str(), GENERIC_WRITE | FILE_WRITE_ATTRIBUTES,
                                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                         nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!handle.valid()) {
        return {std::nullopt, formatWin32Error(::GetLastError())};
    }
    if (::FlushFileBuffers(handle.handle) == 0) {
        return {std::nullopt, formatWin32Error(::GetLastError())};
    }
    handle.close();
    return {true, {}};
#else
    const QByteArray pathNative = QFile::encodeName(filePath);
    ScopedFd fd(::open(pathNative.constData(), O_RDONLY));
    if (fd.fd < 0) {
        return {std::nullopt, formatErrno(errno)};
    }
    if (::fsync(fd.fd) != 0) {
        return {std::nullopt, formatErrno(errno)};
    }
    fd.close();
    return {true, {}};
#endif
}

void syncDirectoryBestEffort(const QString& dirPath) noexcept {
#if defined(_WIN32)
    Q_UNUSED(dirPath);
#else
    if (dirPath.trimmed().isEmpty()) {
        return;
    }
    const QByteArray nativeDir = QFile::encodeName(dirPath);
    ScopedFd dirFd(::open(nativeDir.constData(), O_RDONLY | O_DIRECTORY));
    if (dirFd.fd >= 0) {
        (void)::fsync(dirFd.fd);
    }
#endif
}

Result<bool> restrictToOwnerOnly(const QString& filePath) {
    if (filePath.trimmed().isEmpty()) {
        return {std::nullopt, QStringLiteral("File path must not be empty.")};
    }

#if defined(_WIN32)
    std::vector<std::byte> tokenBuffer;
    PSID userSid = nullptr;
    if (!fetchCurrentUserSid(tokenBuffer, userSid)) {
        return {std::nullopt, formatWin32Error(::GetLastError())};
    }

    EXPLICIT_ACCESS_W ea{};
    ea.grfAccessPermissions = GENERIC_ALL;
    ea.grfAccessMode = SET_ACCESS;
    ea.grfInheritance = NO_INHERITANCE;
    ea.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    ea.Trustee.TrusteeType = TRUSTEE_IS_USER;
    ea.Trustee.ptstrName = static_cast<LPWCH>(userSid);

    PACL newDacl = nullptr;
    const DWORD aclRc = ::SetEntriesInAclW(1, &ea, nullptr, &newDacl);
    if (aclRc != ERROR_SUCCESS || newDacl == nullptr) {
        return {std::nullopt, formatWin32Error(aclRc)};
    }

    std::wstring pathW = toNativeWidePath(filePath);
    const DWORD secRc =
        ::SetNamedSecurityInfoW(pathW.data(), SE_FILE_OBJECT,
                                DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                nullptr, nullptr, newDacl, nullptr);
    ::LocalFree(newDacl);
    if (secRc != ERROR_SUCCESS) {
        return {std::nullopt, formatWin32Error(secRc)};
    }
    return {true, {}};
#else
    const QByteArray nativePath = QFile::encodeName(filePath);
    if (::chmod(nativePath.constData(), S_IRUSR | S_IWUSR) != 0) {
        return {std::nullopt, formatErrno(errno)};
    }
    return {true, {}};
#endif
}

bool isOwnerOnlyRestricted(const QString& filePath) {
    if (filePath.trimmed().isEmpty()) {
        return false;
    }

#if defined(_WIN32)
    std::vector<std::byte> tokenBuffer;
    PSID userSid = nullptr;
    if (!fetchCurrentUserSid(tokenBuffer, userSid)) {
        return false;
    }

    std::wstring pathW = toNativeWidePath(filePath);
    PACL dacl = nullptr;
    PSECURITY_DESCRIPTOR sd = nullptr;
    const DWORD rc =
        ::GetNamedSecurityInfoW(pathW.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr,
                                nullptr, &dacl, nullptr, &sd);
    if (rc != ERROR_SUCCESS || sd == nullptr || dacl == nullptr) {
        if (sd != nullptr) {
            ::LocalFree(sd);
        }
        return false;
    }

    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD revision = 0;
    bool ok = (::GetSecurityDescriptorControl(sd, &control, &revision) != 0) &&
              ((control & SE_DACL_PROTECTED) != 0);

    if (ok) {
        ACL_SIZE_INFORMATION aclInfo{};
        ok = (::GetAclInformation(dacl, &aclInfo, sizeof(aclInfo), AclSizeInformation) != 0) &&
             aclInfo.AceCount > 0;
        for (DWORD i = 0; ok && i < aclInfo.AceCount; ++i) {
            LPVOID acePtr = nullptr;
            if (::GetAce(dacl, i, &acePtr) == 0 || acePtr == nullptr) {
                ok = false;
                break;
            }
            const auto* header = static_cast<const ACE_HEADER*>(acePtr);
            if (header->AceType != ACCESS_ALLOWED_ACE_TYPE) {
                ok = false;
                break;
            }
            const auto* allowAce = static_cast<const ACCESS_ALLOWED_ACE*>(acePtr);
            auto* aceSid = reinterpret_cast<PSID>(const_cast<DWORD*>(&allowAce->SidStart));
            if (::EqualSid(aceSid, userSid) == 0) {
                ok = false;
                break;
            }
        }
    }

    ::LocalFree(sd);
    return ok;
#else
    struct stat st{};
    const QByteArray nativePath = QFile::encodeName(filePath);
    if (::stat(nativePath.constData(), &st) != 0) {
        return false;
    }
    return static_cast<unsigned int>(st.st_mode & 0777) == 0600U;
#endif
}

bool pathsReferToSameFile(const QString& pathA, const QString& pathB) {
#if defined(_WIN32)
    constexpr Qt::CaseSensitivity kPathCase = Qt::CaseInsensitive;
#else
    constexpr Qt::CaseSensitivity kPathCase = Qt::CaseSensitive;
#endif

    const QFileInfo srcInfo(pathA);
    const QFileInfo dstInfo(pathB);

    const QString srcCanonical = srcInfo.canonicalFilePath();
    const QString dstCanonical = dstInfo.canonicalFilePath();
    if (!srcCanonical.isEmpty() && !dstCanonical.isEmpty() &&
        srcCanonical.compare(dstCanonical, kPathCase) == 0) {
        return true;
    }

    const QString srcParent = srcInfo.absoluteDir().canonicalPath();
    const QString dstParent = dstInfo.absoluteDir().canonicalPath();
    if (!srcParent.isEmpty() && !dstParent.isEmpty() &&
        srcParent.compare(dstParent, kPathCase) == 0 &&
        srcInfo.fileName().compare(dstInfo.fileName(), kPathCase) == 0) {
        return true;
    }

#if defined(_WIN32)
    const std::wstring srcW = toNativeWidePath(pathA);
    const std::wstring dstW = toNativeWidePath(pathB);
    ScopedWinHandle srcH(
        ::CreateFileW(srcW.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                      nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    ScopedWinHandle dstH(
        ::CreateFileW(dstW.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                      nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    if (srcH.valid() && dstH.valid()) {
        BY_HANDLE_FILE_INFORMATION srcFileInfo{};
        BY_HANDLE_FILE_INFORMATION dstFileInfo{};
        if (::GetFileInformationByHandle(srcH.handle, &srcFileInfo) != 0 &&
            ::GetFileInformationByHandle(dstH.handle, &dstFileInfo) != 0) {
            return srcFileInfo.dwVolumeSerialNumber == dstFileInfo.dwVolumeSerialNumber &&
                   srcFileInfo.nFileIndexHigh == dstFileInfo.nFileIndexHigh &&
                   srcFileInfo.nFileIndexLow == dstFileInfo.nFileIndexLow;
        }
    }
    return false;
#else
    struct stat srcStat{};
    struct stat dstStat{};
    const QByteArray srcNative = QFile::encodeName(pathA);
    const QByteArray dstNative = QFile::encodeName(pathB);
    if (::stat(srcNative.constData(), &srcStat) == 0 &&
        ::stat(dstNative.constData(), &dstStat) == 0) {
        return srcStat.st_dev == dstStat.st_dev && srcStat.st_ino == dstStat.st_ino;
    }
    return false;
#endif
}

Result<bool> copyFileAtomic(const QString& srcPath, const QString& dstPath) {
    if (srcPath.trimmed().isEmpty()) {
        return {std::nullopt, QStringLiteral("Source database path cannot be empty.")};
    }
    if (dstPath.trimmed().isEmpty()) {
        return {std::nullopt, QStringLiteral("Export destination path cannot be empty.")};
    }

    const QFileInfo srcInfo(srcPath);
    if (!srcInfo.exists() || !srcInfo.isFile()) {
        return {std::nullopt, QStringLiteral("Source database file does not exist: ") + srcPath};
    }

    const QFileInfo outInfo(dstPath);
    const QDir parentDir = outInfo.absoluteDir();
    if (!parentDir.exists()) {
        return {std::nullopt,
                QStringLiteral("Export destination directory does not exist: ") + parentDir.path()};
    }

    if (pathsReferToSameFile(srcPath, dstPath)) {
        return {std::nullopt,
                QStringLiteral("Export destination cannot overwrite the active database file.")};
    }

    const QString tmpPath = dstPath + QStringLiteral(".tmp");

#if defined(_WIN32)
    const std::wstring srcW = toNativeWidePath(srcPath);
    const std::wstring tmpW = toNativeWidePath(tmpPath);

    ScopedWinHandle srcH(::CreateFileW(srcW.c_str(), GENERIC_READ,
                                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                       nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!srcH.valid()) {
        return {std::nullopt, QStringLiteral("Failed to open source database: ") +
                                  formatWin32Error(::GetLastError())};
    }

    ScopedWinHandle dstH(::CreateFileW(tmpW.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                       FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!dstH.valid()) {
        return {std::nullopt, QStringLiteral("Failed to create temporary export file: ") +
                                  formatWin32Error(::GetLastError())};
    }

    std::array<char, kCopyBufferBytes> buffer{};
    for (;;) {
        DWORD bytesRead = 0;
        if (::ReadFile(srcH.handle, buffer.data(), static_cast<DWORD>(buffer.size()), &bytesRead,
                       nullptr) == 0) {
            const DWORD err = ::GetLastError();
            dstH.close();
            QFile::remove(tmpPath);
            return {std::nullopt,
                    QStringLiteral("Failed to read source database: ") + formatWin32Error(err)};
        }
        if (bytesRead == 0) {
            break;
        }

        DWORD totalWritten = 0;
        while (totalWritten < bytesRead) {
            DWORD written = 0;
            if (::WriteFile(dstH.handle, buffer.data() + totalWritten, bytesRead - totalWritten,
                            &written, nullptr) == 0) {
                const DWORD err = ::GetLastError();
                dstH.close();
                QFile::remove(tmpPath);
                return {std::nullopt, QStringLiteral("Failed to write exported database: ") +
                                          formatWin32Error(err)};
            }
            totalWritten += written;
        }
    }

    if (::FlushFileBuffers(dstH.handle) == 0) {
        const DWORD err = ::GetLastError();
        dstH.close();
        QFile::remove(tmpPath);
        return {std::nullopt,
                QStringLiteral("Failed to fsync exported database: ") + formatWin32Error(err)};
    }

    dstH.close();
    srcH.close();

    (void)restrictToOwnerOnly(tmpPath);
#else
    const QByteArray srcNative = QFile::encodeName(srcPath);
    const QByteArray tmpNative = QFile::encodeName(tmpPath);

    ScopedFd srcFd(::open(srcNative.constData(), O_RDONLY));
    if (srcFd.fd < 0) {
        return {std::nullopt,
                QStringLiteral("Failed to open source database: ") + formatErrno(errno)};
    }

    ScopedFd dstFd(::open(tmpNative.constData(), O_WRONLY | O_CREAT | O_TRUNC, 0600));
    if (dstFd.fd < 0) {
        return {std::nullopt,
                QStringLiteral("Failed to create temporary export file: ") + formatErrno(errno)};
    }

    // Enforce owner-only permissions regardless of process umask.
    (void)::fchmod(dstFd.fd, 0600);

    std::array<char, kCopyBufferBytes> buffer{};
    for (;;) {
        const ssize_t bytesRead = ::read(srcFd.fd, buffer.data(), buffer.size());
        if (bytesRead < 0) {
            if (errno == EINTR) {
                continue;
            }
            const int err = errno;
            dstFd.close();
            (void)::unlink(tmpNative.constData());
            return {std::nullopt,
                    QStringLiteral("Failed to read source database: ") + formatErrno(err)};
        }
        if (bytesRead == 0) {
            break;
        }

        ssize_t totalWritten = 0;
        while (totalWritten < bytesRead) {
            const ssize_t written = ::write(dstFd.fd, buffer.data() + totalWritten,
                                            static_cast<std::size_t>(bytesRead - totalWritten));
            if (written < 0) {
                if (errno == EINTR) {
                    continue;
                }
                const int err = errno;
                dstFd.close();
                (void)::unlink(tmpNative.constData());
                return {std::nullopt,
                        QStringLiteral("Failed to write exported database: ") + formatErrno(err)};
            }
            totalWritten += written;
        }
    }

    if (::fsync(dstFd.fd) != 0) {
        const int err = errno;
        dstFd.close();
        (void)::unlink(tmpNative.constData());
        return {std::nullopt,
                QStringLiteral("Failed to fsync exported database: ") + formatErrno(err)};
    }

    dstFd.close();
    srcFd.close();
#endif

    if (const auto replaceRes = atomicReplaceFile(tmpPath, dstPath); !replaceRes.ok()) {
        QFile::remove(tmpPath);
        return {std::nullopt,
                QStringLiteral("Failed to finalize database export: ") + replaceRes.error};
    }

    syncDirectoryBestEffort(parentDir.path());
    return {true, QString{}};
}

} // namespace ste::platform_fs
