#pragma once

#include "utils/Types.h"

#include <QString>

#include <memory>

class QLockFile;

namespace ste {

// RAII single-instance lock tied to the canonical path of a database file (NFR-15).
class SingleInstanceLock {
public:
    SingleInstanceLock() = default;
    ~SingleInstanceLock();

    SingleInstanceLock(const SingleInstanceLock&) = delete;
    SingleInstanceLock& operator=(const SingleInstanceLock&) = delete;
    SingleInstanceLock(SingleInstanceLock&& other) noexcept;
    SingleInstanceLock& operator=(SingleInstanceLock&& other) noexcept;

    Result<bool> acquire(const QString& dbPath);
    void release();

    bool isLocked() const noexcept;
    QString lockFilePath() const;

private:
    std::unique_ptr<QLockFile> m_lockFile;
    QString m_lockFilePath;
};

} // namespace ste
