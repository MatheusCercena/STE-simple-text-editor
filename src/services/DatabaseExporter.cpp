#include "services/DatabaseExporter.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ste {

namespace {

constexpr std::size_t kCopyBufferBytes = 64 * 1024;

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

bool pathsReferToSameFile(const QString& sourcePath, const QString& destPath) {
    const QFileInfo srcInfo(sourcePath);
    const QFileInfo dstInfo(destPath);

    const QString srcCanonical = srcInfo.canonicalFilePath();
    const QString dstCanonical = dstInfo.canonicalFilePath();
    if (!srcCanonical.isEmpty() && !dstCanonical.isEmpty() && srcCanonical == dstCanonical) {
        return true;
    }

    // Also resolve parent directory canonical path + filename for not-yet-existing targets or
    // symlinked directories.
    const QString srcParent = srcInfo.absoluteDir().canonicalPath();
    const QString dstParent = dstInfo.absoluteDir().canonicalPath();
    if (!srcParent.isEmpty() && !dstParent.isEmpty() && srcParent == dstParent &&
        srcInfo.fileName() == dstInfo.fileName()) {
        return true;
    }

    struct stat srcStat{};
    struct stat dstStat{};
    const QByteArray srcNative = QFile::encodeName(sourcePath);
    const QByteArray dstNative = QFile::encodeName(destPath);
    if (::stat(srcNative.constData(), &srcStat) == 0 &&
        ::stat(dstNative.constData(), &dstStat) == 0) {
        return srcStat.st_dev == dstStat.st_dev && srcStat.st_ino == dstStat.st_ino;
    }

    return false;
}

void fsyncParentDirectory(const QString& dirPath) noexcept {
    const QByteArray nativeDir = QFile::encodeName(dirPath);
    ScopedFd dirFd(::open(nativeDir.constData(), O_RDONLY | O_DIRECTORY));
    if (dirFd.fd >= 0) {
        (void)::fsync(dirFd.fd);
    }
}

} // namespace

Result<bool> DatabaseExporter::exportDatabase(const QString& sourceDbPath,
                                              const QString& outputPath) {
    if (sourceDbPath.trimmed().isEmpty()) {
        return {std::nullopt, QStringLiteral("Source database path cannot be empty.")};
    }
    if (outputPath.trimmed().isEmpty()) {
        return {std::nullopt, QStringLiteral("Export destination path cannot be empty.")};
    }

    const QFileInfo srcInfo(sourceDbPath);
    if (!srcInfo.exists() || !srcInfo.isFile()) {
        return {std::nullopt,
                QStringLiteral("Source database file does not exist: ") + sourceDbPath};
    }

    const QFileInfo outInfo(outputPath);
    const QDir parentDir = outInfo.absoluteDir();
    if (!parentDir.exists()) {
        return {std::nullopt,
                QStringLiteral("Export destination directory does not exist: ") + parentDir.path()};
    }

    if (pathsReferToSameFile(sourceDbPath, outputPath)) {
        return {std::nullopt,
                QStringLiteral("Export destination cannot overwrite the active database file.")};
    }

    const QString tmpPath = outputPath + QStringLiteral(".tmp");
    const QByteArray srcNative = QFile::encodeName(sourceDbPath);
    const QByteArray tmpNative = QFile::encodeName(tmpPath);
    const QByteArray outNative = QFile::encodeName(outputPath);

    ScopedFd srcFd(::open(srcNative.constData(), O_RDONLY));
    if (srcFd.fd < 0) {
        const int err = errno;
        return {std::nullopt, QStringLiteral("Failed to open source database: ") +
                                  QString::fromLocal8Bit(std::strerror(err))};
    }

    ScopedFd dstFd(::open(tmpNative.constData(), O_WRONLY | O_CREAT | O_TRUNC, 0600));
    if (dstFd.fd < 0) {
        const int err = errno;
        return {std::nullopt, QStringLiteral("Failed to create temporary export file: ") +
                                  QString::fromLocal8Bit(std::strerror(err))};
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
            return {std::nullopt, QStringLiteral("Failed to read source database: ") +
                                      QString::fromLocal8Bit(std::strerror(err))};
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
                return {std::nullopt, QStringLiteral("Failed to write exported database: ") +
                                          QString::fromLocal8Bit(std::strerror(err))};
            }
            totalWritten += written;
        }
    }

    if (::fsync(dstFd.fd) != 0) {
        const int err = errno;
        dstFd.close();
        (void)::unlink(tmpNative.constData());
        return {std::nullopt, QStringLiteral("Failed to fsync exported database: ") +
                                  QString::fromLocal8Bit(std::strerror(err))};
    }

    dstFd.close();
    srcFd.close();

    if (::rename(tmpNative.constData(), outNative.constData()) != 0) {
        const int err = errno;
        (void)::unlink(tmpNative.constData());
        return {std::nullopt, QStringLiteral("Failed to finalize database export: ") +
                                  QString::fromLocal8Bit(std::strerror(err))};
    }

    fsyncParentDirectory(parentDir.path());
    return {true, QString{}};
}

} // namespace ste
