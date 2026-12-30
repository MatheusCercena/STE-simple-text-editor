#include "persistence/BackupService.h"

#include "persistence/SqliteConnection.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <sqlcipher/sqlite3.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ste {

namespace {

constexpr int kMaxBackupCopies = 2;

struct StmtGuard {
    sqlite3_stmt* stmt = nullptr;

    ~StmtGuard() noexcept { reset(); }

    void reset() noexcept {
        if (stmt != nullptr) {
            sqlite3_finalize(stmt);
            stmt = nullptr;
        }
    }
};

struct FdGuard {
    int fd = -1;

    ~FdGuard() noexcept { reset(); }

    void reset() noexcept {
        if (fd >= 0) {
            ::close(fd);
            fd = -1;
        }
    }
};

struct TempFileGuard {
    QByteArray pathUtf8;
    bool committed = false;

    ~TempFileGuard() noexcept {
        if (!committed && !pathUtf8.isEmpty()) {
            ::unlink(pathUtf8.constData());
        }
    }
};

Result<bool> fsyncFile(const QByteArray& filePathUtf8) {
    FdGuard guard{::open(filePathUtf8.constData(), O_RDONLY)};
    if (guard.fd < 0) {
        return {{},
                QStringLiteral("Failed to open temporary backup for fsync: ") +
                    QString::fromLocal8Bit(std::strerror(errno))};
    }

    if (::fsync(guard.fd) != 0) {
        return {{},
                QStringLiteral("Failed to fsync temporary backup: ") +
                    QString::fromLocal8Bit(std::strerror(errno))};
    }

    guard.reset();
    return {true, {}};
}

void fsyncDirectoryBestEffort(const QByteArray& dirPathUtf8) noexcept {
    FdGuard guard{::open(dirPathUtf8.constData(), O_RDONLY | O_DIRECTORY)};
    if (guard.fd >= 0) {
        (void)::fsync(guard.fd);
    }
}

bool isValidBaseName(const QString& baseName) {
    if (baseName.isEmpty()) {
        return false;
    }
    if (baseName.contains(QLatin1Char('/')) || baseName.contains(QLatin1Char('\\')) ||
        baseName == QStringLiteral(".") || baseName == QStringLiteral("..")) {
        return false;
    }
    return true;
}

} // namespace

Result<QString> BackupService::createAtomicBackup(SqliteConnection& source,
                                                  const QString& backupDir, const QString& baseName,
                                                  int maxBackups) {
    const int clampedMax = std::clamp(maxBackups, 0, kMaxBackupCopies);
    if (clampedMax == 0) {
        return {QString{}, {}};
    }

    if (!source.isOpen() || source.raw() == nullptr) {
        return {{}, QStringLiteral("Source database connection is not open.")};
    }

    const QString trimmedDir = backupDir.trimmed();
    if (trimmedDir.isEmpty()) {
        return {{}, QStringLiteral("Backup directory path is empty.")};
    }

    const QString trimmedBaseName = baseName.trimmed();
    if (!isValidBaseName(trimmedBaseName)) {
        return {{}, QStringLiteral("Invalid backup base name.")};
    }

    QDir dir(trimmedDir);
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        return {{}, QStringLiteral("Failed to create backup directory: ") + trimmedDir};
    }

    const QFileInfo dirInfo(trimmedDir);
    if (!dirInfo.isDir()) {
        return {{}, QStringLiteral("Backup destination is not a directory: ") + trimmedDir};
    }

    const QString bak1Path = dir.filePath(trimmedBaseName + QStringLiteral(".bak1.db"));
    const QString bak2Path = dir.filePath(trimmedBaseName + QStringLiteral(".bak2.db"));
    const QString tmpPath = bak1Path + QStringLiteral(".tmp");

    const QByteArray bak1Utf8 = QFile::encodeName(bak1Path);
    const QByteArray bak2Utf8 = QFile::encodeName(bak2Path);
    const QByteArray tmpUtf8 = QFile::encodeName(tmpPath);
    const QByteArray dirUtf8 = QFile::encodeName(dir.absolutePath());

    // Remove any stale temporary file from an interrupted prior run; VACUUM INTO requires the
    // output file not to exist yet.
    if (::access(tmpUtf8.constData(), F_OK) == 0 && ::unlink(tmpUtf8.constData()) != 0) {
        return {{},
                QStringLiteral("Failed to remove stale temporary backup file: ") +
                    QString::fromLocal8Bit(std::strerror(errno))};
    }

    TempFileGuard tempGuard{tmpUtf8, false};

    // VACUUM INTO creates a consistent snapshot from a live WAL-mode database while inheriting
    // the active SQLCipher encryption context (key and cipher settings) without needing the
    // wiped user passphrase in memory (NFR-16, NFR-19).
    StmtGuard stmtGuard;
    const int prepRc =
        sqlite3_prepare_v2(source.raw(), "VACUUM INTO ?1;", -1, &stmtGuard.stmt, nullptr);
    if (prepRc != SQLITE_OK) {
        return {{},
                QStringLiteral("Failed to prepare VACUUM INTO backup: ") +
                    QString::fromUtf8(sqlite3_errmsg(source.raw()))};
    }

    const int bindRc = sqlite3_bind_text(stmtGuard.stmt, 1, tmpUtf8.constData(),
                                         static_cast<int>(tmpUtf8.size()), SQLITE_TRANSIENT);
    if (bindRc != SQLITE_OK) {
        return {{},
                QStringLiteral("Failed to bind backup destination path: ") +
                    QString::fromUtf8(sqlite3_errmsg(source.raw()))};
    }

    const int stepRc = sqlite3_step(stmtGuard.stmt);
    if (stepRc != SQLITE_DONE) {
        const QString err = QString::fromUtf8(sqlite3_errmsg(source.raw()));
        stmtGuard.reset();
        return {{}, QStringLiteral("Failed to create encrypted backup: ") + err};
    }
    stmtGuard.reset();

    // Restrict backup file permissions to owner-only before promoting it.
    (void)::chmod(tmpUtf8.constData(), S_IRUSR | S_IWUSR);

    const auto syncRes = fsyncFile(tmpUtf8);
    if (!syncRes.ok()) {
        return {{}, syncRes.error};
    }

    // Rotate bak1 -> bak2 only after the new temporary backup is fully written and fsynced.
    if (clampedMax >= 2 && ::access(bak1Utf8.constData(), F_OK) == 0) {
        if (::rename(bak1Utf8.constData(), bak2Utf8.constData()) != 0) {
            return {{},
                    QStringLiteral("Failed to rotate previous backup: ") +
                        QString::fromLocal8Bit(std::strerror(errno))};
        }
    }

    if (::rename(tmpUtf8.constData(), bak1Utf8.constData()) != 0) {
        return {{},
                QStringLiteral("Failed to promote temporary backup: ") +
                    QString::fromLocal8Bit(std::strerror(errno))};
    }

    tempGuard.committed = true;
    fsyncDirectoryBestEffort(dirUtf8);

    return {bak1Path, {}};
}

} // namespace ste
