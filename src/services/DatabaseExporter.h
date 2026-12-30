#pragma once

#include "utils/Types.h"

#include <QString>

namespace ste {

class SecureBuffer;
class SqliteConnection;

class DatabaseExporter {
public:
    // Requires prior wal_checkpoint(TRUNCATE) before copying the .db file.
    static Result<bool> exportDatabase(const QString& sourceDbPath, const QString& outputPath);

    // Exports an open database to outputPath either encrypted with targetPassphrase
    // (when targetPassphrase != nullptr) or as an unencrypted plaintext SQLite database
    // (when targetPassphrase == nullptr), atomically via .tmp + fsync + rename.
    static Result<bool> exportDatabaseWithPassphrase(SqliteConnection& sourceConn,
                                                     const QString& sourceDbPath,
                                                     const QString& outputPath,
                                                     SecureBuffer* targetPassphrase);
};

} // namespace ste
