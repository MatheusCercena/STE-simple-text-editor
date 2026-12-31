#pragma once

#include "utils/Types.h"

#include <QString>

namespace ste {

// Resolves native Linux XDG / QStandardPaths directories for v1.0.0 (NFR-03, ADR 0008).
// Portable mode (portable.flag, adjacent settings.ini) is intentionally deferred to post-v1.0.0.
class AppPaths {
public:
    // Resolves paths using QStandardPaths::AppConfigLocation and AppDataLocation.
    static AppPaths resolve();

    // Resolves paths from explicit base directories (for deterministic unit tests).
    static AppPaths resolve(const QString& configDir, const QString& dataDir);

    const QString& configDir() const noexcept { return m_configDir; }
    const QString& configFilePath() const noexcept { return m_configFilePath; }
    const QString& dataDir() const noexcept { return m_dataDir; }
    const QString& defaultVaultsDir() const noexcept { return m_defaultVaultsDir; }
    const QString& backupsDir() const noexcept { return m_backupsDir; }

    // Creates configDir, dataDir, defaultVaultsDir, and backupsDir if missing.
    // Never throws; returns an error message if any path is empty, invalid, or not writable.
    Result<bool> ensureUserDirs() const;

private:
    AppPaths() = default;

    QString m_configDir;
    QString m_configFilePath;
    QString m_dataDir;
    QString m_defaultVaultsDir;
    QString m_backupsDir;
};

} // namespace ste
