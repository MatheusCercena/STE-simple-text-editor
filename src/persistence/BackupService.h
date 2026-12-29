#pragma once

#include "utils/Types.h"

#include <QString>

namespace ste {

class SqliteConnection;

class BackupService {
public:
    // Executes SQLite Online Backup API writing to .tmp + atomic rename().
    static Result<QString> createAtomicBackup(SqliteConnection& source, const QString& backupDir,
                                              const QString& baseName, int maxBackups);
};

} // namespace ste
