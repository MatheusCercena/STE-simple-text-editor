#pragma once

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QString>

#include <cstdint>

#if defined(_WIN32)
#include <psapi.h>
#include <tlhelp32.h>
#include <windows.h>
#endif

namespace ste::test_metrics {

struct ProcessMemory {
    std::int64_t privateDirtyKb = -1;
    std::int64_t vmRssKb = -1;
    std::int64_t vmHwmKb = -1;
};

#if !defined(_WIN32)
inline std::int64_t parseProcIntField(const QString& path, const QByteArray& prefix) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return -1;
    }
    const QList<QByteArray> lines = file.readAll().split('\n');
    for (const QByteArray& line : lines) {
        if (!line.startsWith(prefix)) {
            continue;
        }
        const QList<QByteArray> parts = line.mid(prefix.size()).simplified().split(' ');
        for (const QByteArray& part : parts) {
            bool ok = false;
            const std::int64_t value = part.toLongLong(&ok);
            if (ok) {
                return value;
            }
        }
    }
    return -1;
}
#endif

inline ProcessMemory readProcessMemory() {
    ProcessMemory m;
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    if (::GetProcessMemoryInfo(::GetCurrentProcess(),
                               reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc),
                               sizeof(pmc)) != 0) {
        m.vmRssKb = static_cast<std::int64_t>(pmc.WorkingSetSize / 1024U);
        m.vmHwmKb = static_cast<std::int64_t>(pmc.PeakWorkingSetSize / 1024U);
        m.privateDirtyKb = static_cast<std::int64_t>(pmc.PrivateUsage / 1024U);
    }
#else
    m.privateDirtyKb =
        parseProcIntField(QStringLiteral("/proc/self/smaps_rollup"), "Private_Dirty:");
    m.vmRssKb = parseProcIntField(QStringLiteral("/proc/self/status"), "VmRSS:");
    m.vmHwmKb = parseProcIntField(QStringLiteral("/proc/self/status"), "VmHWM:");
#endif
    return m;
}

inline int countOpenHandles() {
#if defined(_WIN32)
    DWORD count = 0;
    if (::GetProcessHandleCount(::GetCurrentProcess(), &count) != 0) {
        return static_cast<int>(count);
    }
    return -1;
#else
    const QDir fdDir(QStringLiteral("/proc/self/fd"));
    if (!fdDir.exists()) {
        return -1;
    }
    return static_cast<int>(fdDir.entryList(QDir::NoDotAndDotDot | QDir::AllEntries).size());
#endif
}

inline int countProcessThreads() {
#if defined(_WIN32)
    const DWORD pid = ::GetCurrentProcessId();
    HANDLE snapshot = ::CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return -1;
    }
    THREADENTRY32 te{};
    te.dwSize = sizeof(te);
    int threads = 0;
    if (::Thread32First(snapshot, &te) != 0) {
        do {
            if (te.th32OwnerProcessID == pid) {
                ++threads;
            }
        } while (::Thread32Next(snapshot, &te) != 0);
    }
    ::CloseHandle(snapshot);
    return threads > 0 ? threads : -1;
#else
    return static_cast<int>(parseProcIntField(QStringLiteral("/proc/self/status"), "Threads:"));
#endif
}

inline bool isRunningUnderHeaptrack() {
#if defined(_WIN32)
    return false;
#else
    if (qgetenv("LD_PRELOAD").contains("heaptrack")) {
        return true;
    }
    QFile maps(QStringLiteral("/proc/self/maps"));
    if (maps.open(QIODevice::ReadOnly)) {
        return maps.readAll().contains("libheaptrack");
    }
    return false;
#endif
}

} // namespace ste::test_metrics
