#include "persistence/BackupService.h"

#include "persistence/SqlCipherHeader.h"
#include "persistence/SqliteConnection.h"
#include "utils/PlatformFs.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>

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

struct TempFileGuard {
    QString path;
    bool committed = false;

    ~TempFileGuard() noexcept {
        if (!committed && !path.isEmpty()) {
            QFile::remove(path);
        }
    }
};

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

    // Remove any stale temporary file from an interrupted prior run; VACUUM INTO requires the
    // output file not to exist yet.
    if (QFile::exists(tmpPath) && !QFile::remove(tmpPath)) {
        return {{}, QStringLiteral("Failed to remove stale temporary backup file: ") + tmpPath};
    }

    TempFileGuard tempGuard{tmpPath, false};

    // VACUUM INTO creates a consistent snapshot from a live WAL-mode database while inheriting
    // the active SQLCipher encryption context (key and cipher settings) without needing the
    // wiped user passphrase in memory (NFR-16, NFR-19). SQLite/SQLCipher expects UTF-8 paths on
    // all platforms, including Windows.
    StmtGuard stmtGuard;
    const int prepRc =
        sqlite3_prepare_v2(source.raw(), "VACUUM INTO ?1;", -1, &stmtGuard.stmt, nullptr);
    if (prepRc != SQLITE_OK) {
        return {{},
                QStringLiteral("Failed to prepare VACUUM INTO backup: ") +
                    QString::fromUtf8(sqlite3_errmsg(source.raw()))};
    }

    const QByteArray tmpPathUtf8 = tmpPath.toUtf8();
    const int bindRc = sqlite3_bind_text(stmtGuard.stmt, 1, tmpPathUtf8.constData(),
                                         static_cast<int>(tmpPathUtf8.size()), SQLITE_TRANSIENT);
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
    (void)platform_fs::restrictToOwnerOnly(tmpPath);

    const auto syncRes = platform_fs::syncFile(tmpPath);
    if (!syncRes.ok()) {
        return {{}, QStringLiteral("Failed to fsync temporary backup: ") + syncRes.error};
    }

    // Rotate bak1 -> bak2 only after the new temporary backup is fully written and synced.
    if (clampedMax >= 2 && QFile::exists(bak1Path)) {
        const auto rotateRes = platform_fs::atomicReplaceFile(bak1Path, bak2Path);
        if (!rotateRes.ok()) {
            return {{}, QStringLiteral("Failed to rotate previous backup: ") + rotateRes.error};
        }
    }

    const auto promoteRes = platform_fs::atomicReplaceFile(tmpPath, bak1Path);
    if (!promoteRes.ok()) {
        return {{}, QStringLiteral("Failed to promote temporary backup: ") + promoteRes.error};
    }

    tempGuard.committed = true;
    platform_fs::syncDirectoryBestEffort(dir.absolutePath());

    return {bak1Path, {}};
}

} // namespace ste
