#include "app/SingleInstanceLock.h"

#include <QDir>
#include <QFileInfo>
#include <QLockFile>

namespace ste {

namespace {

QString resolveCanonicalDbPath(const QString& dbPath) {
    const QFileInfo fileInfo(dbPath);
    QString canonicalPath = fileInfo.canonicalFilePath();
    if (!canonicalPath.isEmpty()) {
        return canonicalPath;
    }

    const QFileInfo parentInfo(fileInfo.absolutePath());
    QString canonicalDir = parentInfo.canonicalFilePath();
    if (canonicalDir.isEmpty()) {
        canonicalDir = QDir::cleanPath(fileInfo.absolutePath());
    }
    return QDir(canonicalDir).filePath(fileInfo.fileName());
}

} // namespace

SingleInstanceLock::~SingleInstanceLock() {
    release();
}

SingleInstanceLock::SingleInstanceLock(SingleInstanceLock&& other) noexcept = default;

SingleInstanceLock& SingleInstanceLock::operator=(SingleInstanceLock&& other) noexcept {
    if (this != &other) {
        release();
        m_lockFile = std::move(other.m_lockFile);
        m_lockFilePath = std::move(other.m_lockFilePath);
    }
    return *this;
}

Result<bool> SingleInstanceLock::acquire(const QString& dbPath) {
    if (dbPath.trimmed().isEmpty()) {
        return Result<bool>{std::nullopt, QStringLiteral("Database path is empty.")};
    }

    release();

    const QString canonicalPath = resolveCanonicalDbPath(dbPath);
    const QString targetLockPath = canonicalPath + QStringLiteral(".lock");

    auto lockFile = std::make_unique<QLockFile>(targetLockPath);
    lockFile->setStaleLockTime(0);

    if (!lockFile->tryLock(0)) {
        switch (lockFile->error()) {
        case QLockFile::LockFailedError:
            return Result<bool>{std::nullopt,
                                QStringLiteral("Database is already locked by another instance.")};
        case QLockFile::PermissionError:
            return Result<bool>{std::nullopt,
                                QStringLiteral("Permission denied while creating lock file.")};
        case QLockFile::UnknownError:
        case QLockFile::NoError:
            return Result<bool>{std::nullopt,
                                QStringLiteral("Failed to acquire database lock file.")};
        }
    }

    m_lockFile = std::move(lockFile);
    m_lockFilePath = targetLockPath;
    return Result<bool>{true, {}};
}

void SingleInstanceLock::release() {
    if (m_lockFile) {
        if (m_lockFile->isLocked()) {
            m_lockFile->unlock();
        }
        m_lockFile.reset();
    }
    m_lockFilePath.clear();
}

bool SingleInstanceLock::isLocked() const noexcept {
    return m_lockFile != nullptr && m_lockFile->isLocked();
}

QString SingleInstanceLock::lockFilePath() const {
    return m_lockFilePath;
}

} // namespace ste
