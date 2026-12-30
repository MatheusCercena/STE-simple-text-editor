#include "persistence/BackupService.h"
#include "persistence/DatabaseRepository.h"
#include "persistence/DatabaseWorker.h"
#include "persistence/SqliteConnection.h"
#include "utils/SecureBuffer.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest/QtTest>

#include <memory>

namespace {

ste::SecureBuffer makePassphrase(const char* text) {
    ste::SecureBuffer buf;
    buf.assign(text);
    return buf;
}

std::shared_ptr<ste::SecureBuffer> makeSharedPassphrase(const char* text) {
    auto buf = std::make_shared<ste::SecureBuffer>();
    buf->assign(text);
    return buf;
}

QString readNodePlainText(const QString& dbPath, const char* passphrase, ste::NodeId nodeId) {
    ste::SqliteConnection conn;
    auto pass = makePassphrase(passphrase);
    auto openRes = conn.open(dbPath, pass);
    if (!openRes.ok()) {
        return {};
    }
    if (!conn.runQuickCheck().ok()) {
        return {};
    }
    ste::DatabaseRepository repo(conn);
    auto contentRes = repo.loadNodeContent(nodeId);
    if (!contentRes.ok()) {
        return {};
    }
    return contentRes.value->plainText;
}

} // namespace

class TestBackupService : public QObject {
    Q_OBJECT

private slots:
    void createsEncryptedBackupAndRotatesUpToTwoCopies() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        const QString dbPath = tempDir.filePath(QStringLiteral("notes.db"));
        const QString backupDir = tempDir.filePath(QStringLiteral("backups"));

        ste::SqliteConnection conn;
        auto pass = makePassphrase("backup-secret-passphrase");
        auto openRes = conn.open(dbPath, pass);
        QVERIFY2(openRes.ok(), qPrintable(openRes.error));
        QVERIFY(conn.runQuickCheck().ok());

        ste::DatabaseRepository repo(conn);
        QVERIFY(repo.initializeSchema().ok());

        auto nodeRes = repo.createNode(std::nullopt, 0, QStringLiteral("First Note"));
        QVERIFY(nodeRes.ok());
        const ste::NodeId nodeId = *nodeRes.value;
        QVERIFY(repo.saveNodeContent(nodeId, QStringLiteral("<p>Version 1</p>"),
                                     QStringLiteral("Version 1"))
                    .ok());

        // First backup: creates notes.bak1.db without leaving .tmp behind.
        auto firstBackup =
            ste::BackupService::createAtomicBackup(conn, backupDir, QStringLiteral("notes"), 2);
        QVERIFY2(firstBackup.ok(), qPrintable(firstBackup.error));

        const QString bak1Path = QDir(backupDir).filePath(QStringLiteral("notes.bak1.db"));
        const QString bak2Path = QDir(backupDir).filePath(QStringLiteral("notes.bak2.db"));
        const QString bak3Path = QDir(backupDir).filePath(QStringLiteral("notes.bak3.db"));
        const QString tmpPath = bak1Path + QStringLiteral(".tmp");

        QCOMPARE(*firstBackup.value, bak1Path);
        QVERIFY(QFileInfo::exists(bak1Path));
        QVERIFY(!QFileInfo::exists(bak2Path));
        QVERIFY(!QFileInfo::exists(tmpPath));

        // Verify the backup file is actually encrypted (not plaintext SQLite header).
        {
            QFile rawFile(bak1Path);
            QVERIFY(rawFile.open(QIODevice::ReadOnly));
            const QByteArray header = rawFile.read(16);
            QVERIFY(header.size() == 16);
            QVERIFY(header != QByteArrayLiteral("SQLite format 3\0"));
        }

        // Verify the backup fails to open with a wrong passphrase.
        {
            ste::SqliteConnection wrongConn;
            auto wrongPass = makePassphrase("wrong-passphrase");
            auto wrongOpen = wrongConn.open(bak1Path, wrongPass);
            const bool rejected = !wrongOpen.ok() || !wrongConn.runQuickCheck().ok();
            QVERIFY(rejected);
        }

        // Verify the backup opens with the original passphrase and has Version 1.
        QCOMPARE(readNodePlainText(bak1Path, "backup-secret-passphrase", nodeId),
                 QStringLiteral("Version 1"));

        // Modify source DB and run a second backup: bak1 rotates to bak2, new data goes to bak1.
        QVERIFY(repo.saveNodeContent(nodeId, QStringLiteral("<p>Version 2</p>"),
                                     QStringLiteral("Version 2"))
                    .ok());

        auto secondBackup =
            ste::BackupService::createAtomicBackup(conn, backupDir, QStringLiteral("notes"), 2);
        QVERIFY2(secondBackup.ok(), qPrintable(secondBackup.error));
        QCOMPARE(*secondBackup.value, bak1Path);
        QVERIFY(QFileInfo::exists(bak1Path));
        QVERIFY(QFileInfo::exists(bak2Path));
        QVERIFY(!QFileInfo::exists(tmpPath));

        QCOMPARE(readNodePlainText(bak1Path, "backup-secret-passphrase", nodeId),
                 QStringLiteral("Version 2"));
        QCOMPARE(readNodePlainText(bak2Path, "backup-secret-passphrase", nodeId),
                 QStringLiteral("Version 1"));

        // Modify source DB and run a third backup: still capped at 2 copies (no bak3).
        QVERIFY(repo.saveNodeContent(nodeId, QStringLiteral("<p>Version 3</p>"),
                                     QStringLiteral("Version 3"))
                    .ok());

        auto thirdBackup =
            ste::BackupService::createAtomicBackup(conn, backupDir, QStringLiteral("notes"), 5);
        QVERIFY2(thirdBackup.ok(), qPrintable(thirdBackup.error));
        QVERIFY(QFileInfo::exists(bak1Path));
        QVERIFY(QFileInfo::exists(bak2Path));
        QVERIFY(!QFileInfo::exists(bak3Path));
        QVERIFY(!QFileInfo::exists(tmpPath));

        QCOMPARE(readNodePlainText(bak1Path, "backup-secret-passphrase", nodeId),
                 QStringLiteral("Version 3"));
        QCOMPARE(readNodePlainText(bak2Path, "backup-secret-passphrase", nodeId),
                 QStringLiteral("Version 2"));
    }

    void handlesZeroBackupsAndInvalidDestinationWithoutDestroyingExisting() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        const QString dbPath = tempDir.filePath(QStringLiteral("notes.db"));
        const QString backupDir = tempDir.filePath(QStringLiteral("backups"));

        ste::SqliteConnection conn;
        auto pass = makePassphrase("another-secret");
        QVERIFY(conn.open(dbPath, pass).ok());
        ste::DatabaseRepository repo(conn);
        QVERIFY(repo.initializeSchema().ok());

        // maxBackups == 0 disables backup creation and creates no files.
        auto disabledRes =
            ste::BackupService::createAtomicBackup(conn, backupDir, QStringLiteral("notes"), 0);
        QVERIFY(disabledRes.ok());
        QVERIFY(disabledRes.value->isEmpty());
        QVERIFY(!QFileInfo::exists(backupDir));

        // Create one valid backup first.
        auto okRes =
            ste::BackupService::createAtomicBackup(conn, backupDir, QStringLiteral("notes"), 1);
        QVERIFY(okRes.ok());
        const QString bak1Path = *okRes.value;
        const QByteArray originalBytes = [&]() {
            QFile f(bak1Path);
            (void)f.open(QIODevice::ReadOnly);
            return f.readAll();
        }();
        QVERIFY(!originalBytes.isEmpty());

        // Destination path that is actually a regular file should fail cleanly.
        const QString blockingFile = tempDir.filePath(QStringLiteral("not_a_dir"));
        {
            QFile f(blockingFile);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("x");
        }
        auto failFileDir =
            ste::BackupService::createAtomicBackup(conn, blockingFile, QStringLiteral("notes"), 2);
        QVERIFY(!failFileDir.ok());

        // Invalid baseName should fail cleanly without touching existing bak1.
        auto failBaseName =
            ste::BackupService::createAtomicBackup(conn, backupDir, QStringLiteral("../evil"), 2);
        QVERIFY(!failBaseName.ok());

        QFile f(bak1Path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), originalBytes);
    }

    void workerRunsBackupAsynchronouslyOffUiThread() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        const QString dbPath = tempDir.filePath(QStringLiteral("workspace.db"));
        const QString backupDir = tempDir.filePath(QStringLiteral("worker_backups"));

        QThread workerThread;
        auto* worker = new ste::DatabaseWorker();
        worker->moveToThread(&workerThread);
        QObject::connect(&workerThread, &QThread::finished, worker, &QObject::deleteLater);
        workerThread.start();

        QSignalSpy openedSpy(worker, &ste::DatabaseWorker::databaseOpened);
        QSignalSpy backupSpy(worker, &ste::DatabaseWorker::backupCompleted);
        QSignalSpy treeSpy(worker, &ste::DatabaseWorker::treeNodesUpdated);
        QSignalSpy savedSpy(worker, &ste::DatabaseWorker::nodeSaved);

        QMetaObject::invokeMethod(
            worker, "openDatabase", Qt::QueuedConnection, Q_ARG(QString, dbPath),
            Q_ARG(std::shared_ptr<ste::SecureBuffer>, makeSharedPassphrase("worker-passphrase")),
            Q_ARG(int, 30));
        QVERIFY(openedSpy.wait(5000));
        QCOMPARE(openedSpy.at(0).at(0).toBool(), true);

        QMetaObject::invokeMethod(worker, "createNode", Qt::QueuedConnection,
                                  Q_ARG(std::optional<ste::NodeId>, std::nullopt), Q_ARG(int, 0),
                                  Q_ARG(QString, QStringLiteral("Worker Note")));
        QVERIFY(treeSpy.wait(5000));
        const auto focusId = treeSpy.at(0).at(1).value<std::optional<ste::NodeId>>();
        QVERIFY(focusId.has_value());

        QMetaObject::invokeMethod(worker, "saveNodeContent", Qt::QueuedConnection,
                                  Q_ARG(ste::NodeId, *focusId),
                                  Q_ARG(QString, QStringLiteral("<p>Async backup payload</p>")),
                                  Q_ARG(QString, QStringLiteral("Async backup payload")),
                                  Q_ARG(std::vector<ste::ImageId>, std::vector<ste::ImageId>{}));
        QVERIFY(savedSpy.wait(5000));
        QCOMPARE(savedSpy.at(0).at(1).toBool(), true);

        // Explicit async createBackup slot.
        QMetaObject::invokeMethod(worker, "createBackup", Qt::QueuedConnection,
                                  Q_ARG(QString, backupDir),
                                  Q_ARG(QString, QStringLiteral("workspace")), Q_ARG(int, 2));
        QVERIFY(backupSpy.wait(5000));
        QCOMPARE(backupSpy.count(), 1);
        QCOMPARE(backupSpy.at(0).at(0).toBool(), true);
        const QString firstBackupPath = backupSpy.at(0).at(1).toString();
        QVERIFY(QFileInfo::exists(firstBackupPath));
        QCOMPARE(readNodePlainText(firstBackupPath, "worker-passphrase", *focusId),
                 QStringLiteral("Async backup payload"));

        // Close-time backup hook rotates bak1 -> bak2 and writes a fresh bak1.
        QMetaObject::invokeMethod(worker, "closeDatabase", Qt::QueuedConnection, Q_ARG(bool, true),
                                  Q_ARG(int, 2), Q_ARG(QString, backupDir));
        QVERIFY(backupSpy.wait(5000));
        QCOMPARE(backupSpy.count(), 2);
        QCOMPARE(backupSpy.at(1).at(0).toBool(), true);
        QVERIFY(QFileInfo::exists(QDir(backupDir).filePath(QStringLiteral("workspace.bak1.db"))));
        QVERIFY(QFileInfo::exists(QDir(backupDir).filePath(QStringLiteral("workspace.bak2.db"))));

        workerThread.quit();
        QVERIFY(workerThread.wait(5000));
    }
};

QTEST_MAIN(TestBackupService)
#include "test_backup_service.moc"
