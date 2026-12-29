#pragma once

#include "utils/Types.h"

#include <QString>

namespace ste {

class DatabaseExporter {
public:
    // Requires prior wal_checkpoint(TRUNCATE) before copying/packaging.
    static Result<bool> exportDatabase(const QString& sourceDbPath, const QString& outputPath,
                                       bool compressZip);
};

} // namespace ste
