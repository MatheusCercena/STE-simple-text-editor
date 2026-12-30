#pragma once

#include "utils/Types.h"

#include <QString>

namespace ste {

class SqliteConnection;

class BackupService {
public:
    // Executes a consistent encrypted SQLCipher backup writing to .tmp + fsync + atomic rename().
    // Clamps maxBackups to [0, 2]. When maxBackups <= 0, returns an empty path without creating
    // any files.
    static Result<QString> createAtomicBackup(SqliteConnection& source, const QString& backupDir,
                                              const QString& baseName, int maxBackups);
};

} // namespace ste
