#include "app/SessionController.h"
#include "app/SingleInstanceLock.h"
#include "models/NodeTreeModel.h"
#include "persistence/DatabaseRepository.h"
#include "persistence/DatabaseWorker.h"
#include "persistence/SqliteConnection.h"
#include "ui/MainToolbar.h"
#include "ui/MainWindow.h"
#include "ui/NoteEditor.h"
#include "ui/PasswordDialog.h"
#include "utils/SecureBuffer.h"

#include <QAction>
#include <QFileInfo>
#include <QLockFile>
#include <QMetaObject>
#include <QSignalSpy>
#include <QString>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <memory>
#include <string_view>

namespace {

std::shared_ptr<ste::SecureBuffer> makePassphrase(const char* text) {
    const std::string_view view(text);
    auto buf = std::make_shared<ste::SecureBuffer>(view.size());
    buf->assign(view);
    return buf;
}

struct WorkerFixture {
    QThread thread;
    ste::DatabaseWorker worker;
    ste::MainWindow window;

    WorkerFixture() {
        worker.moveToThread(&thread);
        thread.start();
        window.bindDatabaseWorker(&worker);
    }

    ~WorkerFixture() {
        window.bindDatabaseWorker(nullptr);
        QMetaObject::invokeMethod(
            &worker, [this]() { worker.closeDatabase(false, 0, QString{}); },
            Qt::BlockingQueuedConnection);
        thread.quit();
        thread.wait();
    }
};

} // namespace

class TestVaultLifecycle : public QObject {
    Q_OBJECT

private slots:
    void testUnboundWorkerGuardsDoNotHang() {
        ste::MainWindow window;
        QSignalSpy vaultSpy(&window, &ste::MainWindow::vaultOpened);
        QSignalSpy exportSpy(&window, &ste::MainWindow::databaseExportCompleted);

        window.mainToolbar()->newFileAction()->trigger();
        QCOMPARE(vaultSpy.count(), 1);
        QCOMPARE(vaultSpy.at(0).at(0).toBool(), false);

        window.mainToolbar()->openFileAction()->trigger();
        QCOMPARE(vaultSpy.count(), 2);
        QCOMPARE(vaultSpy.at(1).at(0).toBool(), false);

        window.mainToolbar()->saveAsAction()->trigger();
        QCOMPARE(exportSpy.count(), 1);
        QCOMPARE(exportSpy.at(0).at(0).toBool(), false);
    }

    void testNewFileSaveAsAndOpenFileLifecycle() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        const QString vaultPath = tempDir.filePath(QStringLiteral("alpha.db"));
        const QString savedAsPath = tempDir.filePath(QStringLiteral("alpha-copy.db"));

        WorkerFixture fx;
        QSignalSpy vaultSpy(&fx.window, &ste::MainWindow::vaultOpened);
        QSignalSpy exportSpy(&fx.window, &ste::MainWindow::databaseExportCompleted);

        // Save As before opening any vault must fail cleanly without prompting.
        fx.window.mainToolbar()->saveAsAction()->trigger();
        QCOMPARE(exportSpy.count(), 1);
        QCOMPARE(exportSpy.at(0).at(0).toBool(), false);
        exportSpy.clear();

        // 1. New File: create encrypted vault via toolbar action.
        ste::PasswordDialog::Mode observedMode = ste::PasswordDialog::Mode::Open;
        fx.window.setSaveFileCallback(
            [&vaultPath](const QString&, const QString&, const QString&) { return vaultPath; });
        fx.window.setPasswordCallback(
            [&observedMode](ste::PasswordDialog::Mode mode, const QString&) {
                observedMode = mode;
                return makePassphrase("secret-1234");
            });

        fx.window.mainToolbar()->newFileAction()->trigger();
        QTRY_COMPARE(vaultSpy.count(), 1);
        QCOMPARE(vaultSpy.at(0).at(0).toBool(), true);
        QCOMPARE(vaultSpy.at(0).at(1).toString(), vaultPath);
        QCOMPARE(observedMode, ste::PasswordDialog::Mode::Create);
        QCOMPARE(fx.window.activeDatabasePath(), vaultPath);
        QVERIFY(QFileInfo::exists(vaultPath));
        QCOMPARE(fx.window.nodeTreeModel()->rowCount(), 0);

        // Create a root node and edit its content (leaving it dirty).
        emit fx.window.addSiblingRequested(0);
        QTRY_COMPARE(fx.window.nodeTreeModel()->rowCount(), 1);
        QTRY_VERIFY(fx.window.sessionController()->activeNodeId().has_value());

        const QString expectedText = QStringLiteral("Vault lifecycle test content");
        QSignalSpy contentReadySpy(fx.window.sessionController(),
                                   &ste::SessionController::noteContentReady);
        if (fx.window.noteEditor()->noteDocument() == nullptr) {
            QTRY_VERIFY(contentReadySpy.count() >= 1);
        }
        fx.window.noteEditor()->setPlainText(expectedText);
        QTRY_VERIFY(fx.window.sessionController()->isDirty());

        // 2. Save As: flushes dirty edits and produces an intact encrypted .db copy.
        fx.window.setSaveFileCallback(
            [&savedAsPath](const QString&, const QString&, const QString&) { return savedAsPath; });
        fx.window.mainToolbar()->saveAsAction()->trigger();
        QTRY_COMPARE(exportSpy.count(), 1);
        QCOMPARE(exportSpy.at(0).at(0).toBool(), true);
        QCOMPARE(exportSpy.at(0).at(1).toString(), savedAsPath);
        QVERIFY(QFileInfo::exists(savedAsPath));
        QTRY_VERIFY(!fx.window.sessionController()->isDirty());

        // 3. Open File with wrong password fails cleanly without corrupting state.
        vaultSpy.clear();
        fx.window.setOpenFileCallback(
            [&savedAsPath](const QString&, const QString&) { return savedAsPath; });
        fx.window.setPasswordCallback(
            [&observedMode](ste::PasswordDialog::Mode mode, const QString&) {
                observedMode = mode;
                return makePassphrase("wrong-pass");
            });

        fx.window.mainToolbar()->openFileAction()->trigger();
        QTRY_COMPARE(vaultSpy.count(), 1);
        QCOMPARE(vaultSpy.at(0).at(0).toBool(), false);
        QCOMPARE(observedMode, ste::PasswordDialog::Mode::Open);
        QVERIFY(fx.window.activeDatabasePath().isEmpty());
        QCOMPARE(fx.window.nodeTreeModel()->rowCount(), 0);

        // 4. Open File with correct password restores hierarchy and note content.
        vaultSpy.clear();
        fx.window.setPasswordCallback([](ste::PasswordDialog::Mode, const QString&) {
            return makePassphrase("secret-1234");
        });

        fx.window.mainToolbar()->openFileAction()->trigger();
        QTRY_COMPARE(vaultSpy.count(), 1);
        QCOMPARE(vaultSpy.at(0).at(0).toBool(), true);
        QCOMPARE(vaultSpy.at(0).at(1).toString(), savedAsPath);
        QCOMPARE(fx.window.activeDatabasePath(), savedAsPath);
        QCOMPARE(fx.window.nodeTreeModel()->rowCount(), 1);
        QTRY_COMPARE(fx.window.noteEditor()->toPlainText(), expectedText);
    }

    void testSingleInstanceLockPreventsConcurrentOpen() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        const QString dbPath = tempDir.filePath(QStringLiteral("locked.db"));
        {
            ste::SqliteConnection conn;
            auto pass = makePassphrase("lock-pass-1");
            QVERIFY(conn.open(dbPath, *pass).ok());
            ste::DatabaseRepository repo(conn);
            QVERIFY(repo.initializeSchema().ok());
            conn.close();
        }

        ste::SingleInstanceLock externalLock;
        QVERIFY(externalLock.acquire(dbPath).ok());

        WorkerFixture fx;
        QSignalSpy vaultSpy(&fx.window, &ste::MainWindow::vaultOpened);

        bool passwordPrompted = false;
        fx.window.setOpenFileCallback([&dbPath](const QString&, const QString&) { return dbPath; });
        fx.window.setPasswordCallback(
            [&passwordPrompted](ste::PasswordDialog::Mode, const QString&) {
                passwordPrompted = true;
                return makePassphrase("lock-pass-1");
            });

        fx.window.mainToolbar()->openFileAction()->trigger();
        QCOMPARE(vaultSpy.count(), 1);
        QCOMPARE(vaultSpy.at(0).at(0).toBool(), false);
        QVERIFY(!passwordPrompted);
        QVERIFY(fx.window.activeDatabasePath().isEmpty());

        // Releasing the external lock allows opening the vault normally.
        externalLock.release();
        vaultSpy.clear();

        fx.window.mainToolbar()->openFileAction()->trigger();
        QTRY_COMPARE(vaultSpy.count(), 1);
        QCOMPARE(vaultSpy.at(0).at(0).toBool(), true);
        QVERIFY(passwordPrompted);
        QCOMPARE(fx.window.activeDatabasePath(), dbPath);
    }
};

QTEST_MAIN(TestVaultLifecycle)
#include "test_vault_lifecycle.moc"
