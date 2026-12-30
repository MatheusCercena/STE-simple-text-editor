#include "services/DatabaseExporter.h"

#include "persistence/DatabaseRepository.h"
#include "persistence/SqliteConnection.h"
#include "utils/SecureBuffer.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <sqlite3.h>

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <memory>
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

struct StmtCloser {
    void operator()(sqlite3_stmt* stmt) const noexcept {
        if (stmt != nullptr) {
            sqlite3_finalize(stmt);
        }
    }
};
using UniqueStmt = std::unique_ptr<sqlite3_stmt, StmtCloser>;

QString sqliteErr(sqlite3* db, int rc) {
    if (db != nullptr) {
        const char* msg = sqlite3_errmsg(db);
        if (msg != nullptr && msg[0] != '\0') {
            return QString::fromUtf8(msg);
        }
    }
    const char* err = sqlite3_errstr(rc);
    return err != nullptr ? QString::fromUtf8(err) : QStringLiteral("Unknown SQLite error");
}

Result<bool> copyTableRows(sqlite3* srcDb, sqlite3* dstDb, const char* selectSql,
                           const char* insertSql, int columnCount) {
    sqlite3_stmt* rawSrc = nullptr;
    int rc = sqlite3_prepare_v2(srcDb, selectSql, -1, &rawSrc, nullptr);
    UniqueStmt srcStmt(rawSrc);
    if (rc != SQLITE_OK || !srcStmt) {
        return {std::nullopt,
                QStringLiteral("Failed to prepare source copy query: ") + sqliteErr(srcDb, rc)};
    }

    sqlite3_stmt* rawDst = nullptr;
    rc = sqlite3_prepare_v2(dstDb, insertSql, -1, &rawDst, nullptr);
    UniqueStmt dstStmt(rawDst);
    if (rc != SQLITE_OK || !dstStmt) {
        return {std::nullopt,
                QStringLiteral("Failed to prepare target copy query: ") + sqliteErr(dstDb, rc)};
    }

    for (;;) {
        rc = sqlite3_step(srcStmt.get());
        if (rc == SQLITE_DONE) {
            break;
        }
        if (rc != SQLITE_ROW) {
            return {std::nullopt,
                    QStringLiteral("Failed to read source row: ") + sqliteErr(srcDb, rc)};
        }

        sqlite3_reset(dstStmt.get());
        sqlite3_clear_bindings(dstStmt.get());

        for (int col = 0; col < columnCount; ++col) {
            const int bindIdx = col + 1;
            const int colType = sqlite3_column_type(srcStmt.get(), col);
            int bindRc = SQLITE_OK;
            switch (colType) {
            case SQLITE_NULL:
                bindRc = sqlite3_bind_null(dstStmt.get(), bindIdx);
                break;
            case SQLITE_INTEGER:
                bindRc = sqlite3_bind_int64(dstStmt.get(), bindIdx,
                                            sqlite3_column_int64(srcStmt.get(), col));
                break;
            case SQLITE_FLOAT:
                bindRc = sqlite3_bind_double(dstStmt.get(), bindIdx,
                                             sqlite3_column_double(srcStmt.get(), col));
                break;
            case SQLITE_TEXT: {
                const auto* txt =
                    reinterpret_cast<const char*>(sqlite3_column_text(srcStmt.get(), col));
                const int bytes = sqlite3_column_bytes(srcStmt.get(), col);
                bindRc = sqlite3_bind_text(dstStmt.get(), bindIdx, txt ? txt : "", bytes,
                                           SQLITE_TRANSIENT);
                break;
            }
            case SQLITE_BLOB: {
                const void* blob = sqlite3_column_blob(srcStmt.get(), col);
                const int bytes = sqlite3_column_bytes(srcStmt.get(), col);
                bindRc = sqlite3_bind_blob(dstStmt.get(), bindIdx, blob ? blob : "", bytes,
                                           SQLITE_TRANSIENT);
                break;
            }
            default:
                bindRc = sqlite3_bind_null(dstStmt.get(), bindIdx);
                break;
            }
            if (bindRc != SQLITE_OK) {
                return {std::nullopt, QStringLiteral("Failed to bind column during export: ") +
                                          sqliteErr(dstDb, bindRc)};
            }
        }

        const int insRc = sqlite3_step(dstStmt.get());
        if (insRc != SQLITE_DONE) {
            return {std::nullopt,
                    QStringLiteral("Failed to insert exported row: ") + sqliteErr(dstDb, insRc)};
        }
    }

    return {true, {}};
}

void removeTempFiles(const QString& tmpPath) noexcept {
    QFile::remove(tmpPath);
    QFile::remove(tmpPath + QStringLiteral("-wal"));
    QFile::remove(tmpPath + QStringLiteral("-shm"));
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

Result<bool> DatabaseExporter::exportDatabaseWithPassphrase(SqliteConnection& sourceConn,
                                                            const QString& sourceDbPath,
                                                            const QString& outputPath,
                                                            SecureBuffer* targetPassphrase) {
    if (!sourceConn.isOpen() || sourceConn.raw() == nullptr) {
        return {std::nullopt, QStringLiteral("Source database connection is not open.")};
    }
    if (outputPath.trimmed().isEmpty()) {
        return {std::nullopt, QStringLiteral("Export destination path cannot be empty.")};
    }

    const QFileInfo outInfo(outputPath);
    const QDir parentDir = outInfo.absoluteDir();
    if (!parentDir.exists()) {
        return {std::nullopt,
                QStringLiteral("Export destination directory does not exist: ") + parentDir.path()};
    }

    if (!sourceDbPath.trimmed().isEmpty() && pathsReferToSameFile(sourceDbPath, outputPath)) {
        return {std::nullopt,
                QStringLiteral("Export destination cannot overwrite the active database file.")};
    }

    if (const auto cpRes = sourceConn.checkpointTruncate(); !cpRes.ok()) {
        return {std::nullopt,
                QStringLiteral("WAL checkpoint failed before export: ") + cpRes.error};
    }

    // Fast path: unencrypted source exported without password can use atomic file copy directly.
    if (targetPassphrase == nullptr && !sourceConn.isEncrypted() &&
        !sourceDbPath.trimmed().isEmpty()) {
        return exportDatabase(sourceDbPath, outputPath);
    }

    const QString tmpPath = outputPath + QStringLiteral(".tmp");
    removeTempFiles(tmpPath);

    {
        SqliteConnection targetConn;
        const Result<bool> openRes = (targetPassphrase != nullptr)
                                         ? targetConn.open(tmpPath, *targetPassphrase)
                                         : targetConn.openUnencrypted(tmpPath);
        if (!openRes.ok()) {
            removeTempFiles(tmpPath);
            return {std::nullopt,
                    QStringLiteral("Failed to create export database: ") + openRes.error};
        }

        DatabaseRepository targetRepo(targetConn);
        if (const auto schemaRes = targetRepo.initializeSchema(); !schemaRes.ok()) {
            targetConn.close();
            removeTempFiles(tmpPath);
            return {std::nullopt,
                    QStringLiteral("Failed to initialize export schema: ") + schemaRes.error};
        }

        sqlite3* srcDb = sourceConn.raw();
        sqlite3* dstDb = targetConn.raw();

        if (sqlite3_exec(dstDb, "PRAGMA foreign_keys = OFF; BEGIN IMMEDIATE;", nullptr, nullptr,
                         nullptr) != SQLITE_OK) {
            const QString err = sqliteErr(dstDb, SQLITE_ERROR);
            targetConn.close();
            removeTempFiles(tmpPath);
            return {std::nullopt, QStringLiteral("Failed to begin export transaction: ") + err};
        }

        const auto failCleanup = [&](const QString& message) -> Result<bool> {
            sqlite3_exec(dstDb, "ROLLBACK;", nullptr, nullptr, nullptr);
            targetConn.close();
            removeTempFiles(tmpPath);
            return {std::nullopt, message};
        };

        if (const auto r = copyTableRows(
                srcDb, dstDb,
                "SELECT id, parent_id, sort_order, title, is_deleted, deleted_at, "
                "created_at, updated_at FROM nodes;",
                "INSERT INTO nodes (id, parent_id, sort_order, title, is_deleted, deleted_at, "
                "created_at, updated_at) VALUES (?, ?, ?, ?, ?, ?, ?, ?);",
                8);
            !r.ok()) {
            return failCleanup(r.error);
        }

        if (const auto r = copyTableRows(
                srcDb, dstDb, "SELECT node_id, content_html, content_plain FROM node_contents;",
                "INSERT INTO node_contents (node_id, content_html, content_plain) "
                "VALUES (?, ?, ?);",
                3);
            !r.ok()) {
            return failCleanup(r.error);
        }

        if (const auto r = copyTableRows(
                srcDb, dstDb,
                "SELECT id, sha256_hash, webp_blob, width, height, byte_size, created_at "
                "FROM node_images;",
                "INSERT INTO node_images (id, sha256_hash, webp_blob, width, height, byte_size, "
                "created_at) VALUES (?, ?, ?, ?, ?, ?, ?);",
                7);
            !r.ok()) {
            return failCleanup(r.error);
        }

        if (const auto r =
                copyTableRows(srcDb, dstDb, "SELECT node_id, image_id FROM node_image_refs;",
                              "INSERT INTO node_image_refs (node_id, image_id) VALUES (?, ?);", 2);
            !r.ok()) {
            return failCleanup(r.error);
        }

        if (const auto r = copyTableRows(srcDb, dstDb, "SELECT key, value FROM vault_meta;",
                                         "INSERT INTO vault_meta (key, value) VALUES (?, ?);", 2);
            !r.ok()) {
            return failCleanup(r.error);
        }

        constexpr const char* kRebuildFtsSql =
            "INSERT INTO nodes_fts (rowid, title, content_plain) "
            "SELECT n.id, n.title, COALESCE(c.content_plain, '') "
            "FROM nodes n "
            "LEFT JOIN node_contents c ON c.node_id = n.id "
            "WHERE n.is_deleted = 0;";
        if (sqlite3_exec(dstDb, kRebuildFtsSql, nullptr, nullptr, nullptr) != SQLITE_OK) {
            return failCleanup(QStringLiteral("Failed to rebuild FTS5 index during export: ") +
                               sqliteErr(dstDb, SQLITE_ERROR));
        }

        if (sqlite3_exec(dstDb, "COMMIT; PRAGMA foreign_keys = ON;", nullptr, nullptr, nullptr) !=
            SQLITE_OK) {
            return failCleanup(QStringLiteral("Failed to commit export transaction: ") +
                               sqliteErr(dstDb, SQLITE_ERROR));
        }

        if (const auto cpTarget = targetConn.checkpointTruncate(); !cpTarget.ok()) {
            targetConn.close();
            removeTempFiles(tmpPath);
            return {std::nullopt,
                    QStringLiteral("Failed to checkpoint exported database: ") + cpTarget.error};
        }

        targetConn.close();
    }

    // Remove any WAL/SHM sidecars left for tmpPath after clean close.
    QFile::remove(tmpPath + QStringLiteral("-wal"));
    QFile::remove(tmpPath + QStringLiteral("-shm"));

    const QByteArray tmpNative = QFile::encodeName(tmpPath);
    const QByteArray outNative = QFile::encodeName(outputPath);

    // Enforce owner-only permissions (0600) and fsync before atomic rename.
    (void)::chmod(tmpNative.constData(), 0600);
    {
        ScopedFd tmpFd(::open(tmpNative.constData(), O_RDONLY));
        if (tmpFd.fd >= 0 && ::fsync(tmpFd.fd) != 0) {
            const int err = errno;
            tmpFd.close();
            removeTempFiles(tmpPath);
            return {std::nullopt, QStringLiteral("Failed to fsync exported database: ") +
                                      QString::fromLocal8Bit(std::strerror(err))};
        }
    }

    if (::rename(tmpNative.constData(), outNative.constData()) != 0) {
        const int err = errno;
        removeTempFiles(tmpPath);
        return {std::nullopt, QStringLiteral("Failed to finalize database export: ") +
                                  QString::fromLocal8Bit(std::strerror(err))};
    }

    fsyncParentDirectory(parentDir.path());
    return {true, QString{}};
}

} // namespace ste
