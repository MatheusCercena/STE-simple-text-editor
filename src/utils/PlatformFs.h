#pragma once

#include "utils/Types.h"

#include <QString>

namespace ste::platform_fs {

// Atomically replaces dstPath with srcPath, overwriting dstPath if it already exists on all
// supported platforms (POSIX rename() / Win32 MoveFileExW with REPLACE_EXISTING | WRITE_THROUGH).
Result<bool> atomicReplaceFile(const QString& srcPath, const QString& dstPath);

// Flushes buffered writes for filePath to durable storage (POSIX fsync() / Win32 FlushFileBuffers).
Result<bool> syncFile(const QString& filePath);

// Best-effort sync of directory metadata after atomic renames (POSIX fsync(dir) / Win32 no-op).
void syncDirectoryBestEffort(const QString& dirPath) noexcept;

// Restricts file permissions to the current user only (POSIX chmod 0600 / Win32 protected DACL).
Result<bool> restrictToOwnerOnly(const QString& filePath);

// Returns true when filePath has owner-only permissions (0600 on POSIX; protected owner-only DACL
// on Windows). Intended primarily for security verification tests.
bool isOwnerOnlyRestricted(const QString& filePath);

// Returns true when pathA and pathB refer to the same underlying file (canonical paths + inode on
// POSIX or volume/file index on Windows).
bool pathsReferToSameFile(const QString& pathA, const QString& pathB);

// Copies srcPath to dstPath atomically via dstPath + ".tmp", enforcing owner-only permissions,
// flushing data to disk, and replacing dstPath atomically. Rejects self-overwrite.
Result<bool> copyFileAtomic(const QString& srcPath, const QString& dstPath);

} // namespace ste::platform_fs
