#include "app/AppPaths.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

#include <array>

namespace ste {
namespace {

QString cleanDirPath(const QString& path) {
    const QString trimmed = path.trimmed();
    if (trimmed.isEmpty()) {
        return QString{};
    }
    return QDir::cleanPath(trimmed);
}

QString joinCleaned(const QString& baseDir, const QString& child) {
    if (baseDir.isEmpty()) {
        return QString{};
    }
    return QDir::cleanPath(QDir(baseDir).filePath(child));
}

Result<bool> ensureSingleDir(const QString& dirPath, const char* label) {
    if (dirPath.isEmpty()) {
        return {std::nullopt,
                QStringLiteral("%1 directory path is empty.").arg(QLatin1String(label))};
    }

    const QFileInfo info(dirPath);
    if (info.exists() && !info.isDir()) {
        return {std::nullopt, QStringLiteral("%1 path exists and is not a directory: %2")
                                  .arg(QLatin1String(label), dirPath)};
    }

    QDir dir;
    if (!dir.mkpath(dirPath)) {
        return {
            std::nullopt,
            QStringLiteral("Failed to create %1 directory: %2").arg(QLatin1String(label), dirPath)};
    }

    const QFileInfo verified(dirPath);
    if (!verified.exists() || !verified.isDir()) {
        return {std::nullopt, QStringLiteral("%1 directory is unavailable after creation: %2")
                                  .arg(QLatin1String(label), dirPath)};
    }

    return {true, QString{}};
}

} // namespace

AppPaths AppPaths::resolve() {
    const QString configBase = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    const QString dataBase = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return resolve(configBase, dataBase);
}

AppPaths AppPaths::resolve(const QString& configDir, const QString& dataDir) {
    AppPaths paths;
    paths.m_configDir = cleanDirPath(configDir);
    paths.m_configFilePath = joinCleaned(paths.m_configDir, QStringLiteral("settings.ini"));
    paths.m_dataDir = cleanDirPath(dataDir);
    paths.m_defaultVaultsDir = joinCleaned(paths.m_dataDir, QStringLiteral("vaults"));
    paths.m_backupsDir = joinCleaned(paths.m_dataDir, QStringLiteral("backups"));
    return paths;
}

Result<bool> AppPaths::ensureUserDirs() const {
    const std::array<std::pair<const QString*, const char*>, 4> dirs = {{
        {&m_configDir, "Config"},
        {&m_dataDir, "Data"},
        {&m_defaultVaultsDir, "Vaults"},
        {&m_backupsDir, "Backups"},
    }};

    for (const auto& [pathPtr, label] : dirs) {
        const Result<bool> result = ensureSingleDir(*pathPtr, label);
        if (!result.ok()) {
            return result;
        }
    }

    return {true, QString{}};
}

} // namespace ste
