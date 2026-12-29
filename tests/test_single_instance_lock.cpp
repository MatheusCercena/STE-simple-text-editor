#include "app/SingleInstanceLock.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <type_traits>

class TestSingleInstanceLock final : public QObject {
    Q_OBJECT

private slots:
    void copyOperationsAreDeleted() {
        static_assert(!std::is_copy_constructible_v<ste::SingleInstanceLock>);
        static_assert(!std::is_copy_assignable_v<ste::SingleInstanceLock>);
        QVERIFY(true);
    }

    void emptyPathFails() {
        ste::SingleInstanceLock lock;
        const auto res = lock.acquire(QStringLiteral("   "));
        QVERIFY(!res.ok());
        QVERIFY(!res.error.isEmpty());
        QVERIFY(!lock.isLocked());
        QVERIFY(lock.lockFilePath().isEmpty());
    }

    void acquireBlocksSecondLockAndReleaseAllowsReacquire() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        const QString dbPath = tempDir.filePath(QStringLiteral("notes.db"));
        QFile dbFile(dbPath);
        QVERIFY(dbFile.open(QIODevice::WriteOnly));
        dbFile.close();

        ste::SingleInstanceLock first;
        const auto firstRes = first.acquire(dbPath);
        QVERIFY2(firstRes.ok(), qPrintable(firstRes.error));
        QVERIFY(firstRes.value.value_or(false));
        QVERIFY(first.isLocked());
        QVERIFY(!first.lockFilePath().isEmpty());

        ste::SingleInstanceLock second;
        const auto secondRes = second.acquire(dbPath);
        QVERIFY(!secondRes.ok());
        QVERIFY(!secondRes.error.isEmpty());
        QVERIFY(!second.isLocked());

        first.release();
        QVERIFY(!first.isLocked());
        QVERIFY(first.lockFilePath().isEmpty());

        const auto reacquireRes = second.acquire(dbPath);
        QVERIFY2(reacquireRes.ok(), qPrintable(reacquireRes.error));
        QVERIFY(second.isLocked());
    }

    void destructorReleasesLockAutomatically() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        const QString dbPath = tempDir.filePath(QStringLiteral("auto_unlock.db"));

        {
            ste::SingleInstanceLock scoped;
            const auto res = scoped.acquire(dbPath);
            QVERIFY2(res.ok(), qPrintable(res.error));
            QVERIFY(scoped.isLocked());
        }

        ste::SingleInstanceLock afterScope;
        const auto res = afterScope.acquire(dbPath);
        QVERIFY2(res.ok(), qPrintable(res.error));
        QVERIFY(afterScope.isLocked());
    }

    void canonicalPathMatchesRelativeAndSymlink() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        const QString dbPath = tempDir.filePath(QStringLiteral("real.db"));
        QFile dbFile(dbPath);
        QVERIFY(dbFile.open(QIODevice::WriteOnly));
        dbFile.close();

        const QString symlinkPath = tempDir.filePath(QStringLiteral("alias.db"));
        if (!QFile::link(dbPath, symlinkPath)) {
            QSKIP("Symlink creation is not supported in this environment.");
        }

        ste::SingleInstanceLock first;
        QVERIFY(first.acquire(dbPath).ok());

        ste::SingleInstanceLock viaSymlink;
        const auto res = viaSymlink.acquire(symlinkPath);
        QVERIFY(!res.ok());
        QVERIFY(!viaSymlink.isLocked());
    }
};

QTEST_GUILESS_MAIN(TestSingleInstanceLock)
#include "test_single_instance_lock.moc"
