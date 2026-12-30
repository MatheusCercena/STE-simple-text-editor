#include "persistence/DatabaseWorker.h"
#include "services/SpellChecker.h"
#include "utils/MemoryTuning.h"

#include <QByteArray>
#include <QFile>
#include <QMetaObject>
#include <QSignalSpy>
#include <QString>
#include <QTemporaryDir>
#include <QTextDocument>
#include <QThread>
#include <QtTest>

#include <cstdint>
#include <vector>

namespace {

std::int64_t parseProcKbField(const QString& path, const QByteArray& prefix) {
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
            const std::int64_t val = part.toLongLong(&ok);
            if (ok) {
                return val;
            }
        }
    }
    return -1;
}

class EnvVarGuard {
public:
    explicit EnvVarGuard(const char* name)
        : m_name(name), m_wasSet(qEnvironmentVariableIsSet(name)), m_previousValue(qgetenv(name)) {}

    ~EnvVarGuard() {
        if (m_wasSet) {
            qputenv(m_name, m_previousValue);
        } else {
            qunsetenv(m_name);
        }
    }

    EnvVarGuard(const EnvVarGuard&) = delete;
    EnvVarGuard& operator=(const EnvVarGuard&) = delete;

private:
    const char* m_name;
    bool m_wasSet = false;
    QByteArray m_previousValue;
};

} // namespace

class TestMemoryTuning : public QObject {
    Q_OBJECT

private slots:
    void testConfigureAllocatorOptOutViaEnv() {
        EnvVarGuard guard(ste::kDisableAllocatorTuningEnvVar);

        // Truthy values ("1") disable allocator tuning.
        qputenv(ste::kDisableAllocatorTuningEnvVar, "1");
        QCOMPARE(ste::configureProcessAllocator(), false);
        QCOMPARE(ste::configureProcessAllocator(), false);

        // Falsy values ("0" and empty string "") do NOT disable allocator tuning.
        constexpr bool kExpectedWhenEnabled =
#if defined(__GLIBC__)
            !ste::isAddressSanitizerBuild();
#else
            false;
#endif

        qputenv(ste::kDisableAllocatorTuningEnvVar, "0");
        QCOMPARE(ste::configureProcessAllocator(), kExpectedWhenEnabled);

        qputenv(ste::kDisableAllocatorTuningEnvVar, "");
        QCOMPARE(ste::configureProcessAllocator(), kExpectedWhenEnabled);
    }

    void testConfigureAllocatorDefaultAndIdempotent() {
        EnvVarGuard guard(ste::kDisableAllocatorTuningEnvVar);
        qunsetenv(ste::kDisableAllocatorTuningEnvVar);

        const bool first = ste::configureProcessAllocator();
        const bool second = ste::configureProcessAllocator();

#if defined(__GLIBC__)
        if constexpr (ste::isAddressSanitizerBuild()) {
            QCOMPARE(first, false);
            QCOMPARE(second, false);
        } else {
            QCOMPARE(first, true);
            QCOMPARE(second, true);
        }
#else
        QCOMPARE(first, false);
        QCOMPARE(second, false);
#endif
    }

    void testTrimProcessHeapSafeAndIdempotent() {
        {
            std::vector<std::vector<std::uint8_t>> chunks;
            chunks.reserve(64);
            for (int i = 0; i < 64; ++i) {
                chunks.emplace_back(32 * 1024, static_cast<std::uint8_t>(i));
            }
        }

        const bool first = ste::trimProcessHeap();
        const bool second = ste::trimProcessHeap();

#if defined(__GLIBC__)
        if constexpr (ste::isAddressSanitizerBuild()) {
            QCOMPARE(first, false);
            QCOMPARE(second, false);
        } else {
            Q_UNUSED(first);
            Q_UNUSED(second);
        }
#else
        QCOMPARE(first, false);
        QCOMPARE(second, false);
#endif
    }

    void testQuiescentHooksInWorkerAndSpellChecker() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString dbPath = tempDir.filePath(QStringLiteral("tuning-test.db"));

        QThread workerThread;
        ste::DatabaseWorker worker;
        worker.moveToThread(&workerThread);
        workerThread.start();

        auto waitForSignal = [](QSignalSpy& spy) { return !spy.isEmpty() || spy.wait(5000); };

        QSignalSpy openedSpy(&worker, &ste::DatabaseWorker::databaseOpened);
        QMetaObject::invokeMethod(
            &worker, [&worker, dbPath]() { worker.openDatabase(dbPath, nullptr, 30, true); },
            Qt::QueuedConnection);
        QVERIFY(waitForSignal(openedSpy));
        QCOMPARE(openedSpy.at(0).at(0).toBool(), true);

        // Populate enough SQLite pages (~2.5 MB) to warm the pager cache before invoking the
        // quiescent DatabaseWorker::releaseMemory() hook.
        const QString payload = QString(32 * 1024, QLatin1Char('A'));
        const QString html = QStringLiteral("<p>") + payload + QStringLiteral("</p>");
        std::vector<ste::NodeId> nodeIds;
        nodeIds.reserve(40);
        for (int i = 0; i < 40; ++i) {
            QSignalSpy treeSpy(&worker, &ste::DatabaseWorker::treeNodesUpdated);
            QMetaObject::invokeMethod(
                &worker,
                [&worker, i]() {
                    worker.createNode(std::nullopt, i, QStringLiteral("PageNode %1").arg(i));
                },
                Qt::QueuedConnection);
            QVERIFY(waitForSignal(treeSpy));
            const auto focusId = treeSpy.at(0).at(1).value<std::optional<ste::NodeId>>();
            QVERIFY(focusId.has_value());
            nodeIds.push_back(*focusId);

            QSignalSpy saveSpy(&worker, &ste::DatabaseWorker::nodeSaved);
            QMetaObject::invokeMethod(
                &worker,
                [&worker, id = *focusId, html, payload]() {
                    worker.saveNodeContent(id, html, payload, {});
                },
                Qt::QueuedConnection);
            QVERIFY(waitForSignal(saveSpy));
            QCOMPARE(saveSpy.at(0).at(1).toBool(), true);
        }

        // Warm the SQLite pager cache by reading back all populated nodes.
        for (const ste::NodeId id : nodeIds) {
            QSignalSpy fetchSpy(&worker, &ste::DatabaseWorker::nodeContentLoaded);
            QMetaObject::invokeMethod(
                &worker, [&worker, id]() { worker.fetchNodeContent(id); }, Qt::QueuedConnection);
            QVERIFY(waitForSignal(fetchSpy));
        }

        const std::int64_t dirtyBeforeKb =
            parseProcKbField(QStringLiteral("/proc/self/smaps_rollup"), "Private_Dirty:");
        const std::int64_t rssBeforeKb =
            parseProcKbField(QStringLiteral("/proc/self/status"), "VmRSS:");

        QMetaObject::invokeMethod(
            &worker, [&worker]() { worker.releaseMemory(); }, Qt::BlockingQueuedConnection);

        const std::int64_t dirtyAfterReleaseKb =
            parseProcKbField(QStringLiteral("/proc/self/smaps_rollup"), "Private_Dirty:");
        const std::int64_t rssAfterReleaseKb =
            parseProcKbField(QStringLiteral("/proc/self/status"), "VmRSS:");

        QMetaObject::invokeMethod(
            &worker, [&worker]() { worker.closeDatabase(false, 0, QString{}); },
            Qt::BlockingQueuedConnection);

        const std::int64_t dirtyAfterCloseKb =
            parseProcKbField(QStringLiteral("/proc/self/smaps_rollup"), "Private_Dirty:");
        const std::int64_t rssAfterCloseKb =
            parseProcKbField(QStringLiteral("/proc/self/status"), "VmRSS:");

        qInfo().noquote() << QStringLiteral(
                                 "[MEMORY_TUNING WORKER] Private_Dirty: before=%1 kB -> "
                                 "after_release=%2 kB -> after_close=%3 kB | "
                                 "VmRSS: before=%4 kB -> after_release=%5 kB -> after_close=%6 kB")
                                 .arg(dirtyBeforeKb)
                                 .arg(dirtyAfterReleaseKb)
                                 .arg(dirtyAfterCloseKb)
                                 .arg(rssBeforeKb)
                                 .arg(rssAfterReleaseKb)
                                 .arg(rssAfterCloseKb);

        workerThread.quit();
        workerThread.wait();

        QTextDocument doc;
        ste::SpellChecker checker(&doc);
        checker.unloadDictionary(true);
        checker.unloadDictionary(false);
        QCOMPARE(checker.isDictionaryLoaded(), false);
    }
};

QTEST_MAIN(TestMemoryTuning)
#include "test_memory_tuning.moc"
