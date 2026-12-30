#include "app/SessionController.h"
#include "app/SingleInstanceLock.h"
#include "app/WelcomeContent.h"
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

    void testStartupWizardCreatesUnencryptedVaultWithWelcomeNote() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        WorkerFixture fx;
        const QString defaultDir = tempDir.filePath(QStringLiteral("default-share"));
        fx.window.setDefaultVaultDirectoryOverride(defaultDir);

        QString observedEncMsg;
        QString observedLocMsg;
        fx.window.setEncryptionChoiceCallback(
            [&observedEncMsg](const QString&, const QString& msg) {
                observedEncMsg = msg;
                return ste::MainWindow::EncryptionChoice::WithoutPassword;
            });
        fx.window.setVaultLocationChoiceCallback(
            [&observedLocMsg](const QString&, const QString& msg) {
                observedLocMsg = msg;
                return ste::MainWindow::VaultLocationChoice::DefaultFolder;
            });

        QSignalSpy vaultSpy(&fx.window, &ste::MainWindow::vaultOpened);
        fx.window.initializeStartupVault();

        QTRY_COMPARE(vaultSpy.count(), 1);
        QCOMPARE(vaultSpy.at(0).at(0).toBool(), true);
        QVERIFY(observedEncMsg.contains(QStringLiteral("Settings")));
        QVERIFY(observedLocMsg.contains(defaultDir));

        const QString expectedDbPath = defaultDir + QStringLiteral("/notebook.db");
        QCOMPARE(fx.window.activeDatabasePath(), expectedDbPath);
        QVERIFY(!fx.window.isActiveDatabaseEncrypted());
        QVERIFY(QFileInfo::exists(expectedDbPath));
        QVERIFY(!ste::SqliteConnection::isEncryptedDatabaseFile(expectedDbPath));

        // Verify the single initial welcome note ("My first note") is seeded and loaded.
        QCOMPARE(fx.window.nodeTreeModel()->rowCount(), 1);
        const QModelIndex firstIdx = fx.window.nodeTreeModel()->index(0, 0);
        QCOMPARE(firstIdx.data(Qt::DisplayRole).toString(), ste::WelcomeContent::title());
        QCOMPARE(ste::WelcomeContent::title(), QStringLiteral("My first note"));
        QTRY_VERIFY(
            fx.window.noteEditor()->toPlainText().contains(QStringLiteral("Simple Text Editor")));
        QVERIFY(!fx.window.headingIndexContainer()->isHidden());
    }

    void testNewFileSaveAsModesAndWrongPasswordRetry() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        const QString vaultPath = tempDir.filePath(QStringLiteral("alpha.db"));
        const QString savedAsEncPath = tempDir.filePath(QStringLiteral("alpha-enc-copy.db"));
        const QString savedAsPlainPath = tempDir.filePath(QStringLiteral("alpha-plain-copy.db"));

        WorkerFixture fx;
        QSignalSpy vaultSpy(&fx.window, &ste::MainWindow::vaultOpened);
        QSignalSpy exportSpy(&fx.window, &ste::MainWindow::databaseExportCompleted);

        // Save As before opening any vault must fail cleanly without prompting.
        fx.window.mainToolbar()->saveAsAction()->trigger();
        QCOMPARE(exportSpy.count(), 1);
        QCOMPARE(exportSpy.at(0).at(0).toBool(), false);
        exportSpy.clear();

        // 1. New File: encrypted vault in custom folder -> creates welcome note ("My first note").
        ste::PasswordDialog::Mode observedMode = ste::PasswordDialog::Mode::Open;
        fx.window.setEncryptionChoiceCallback([](const QString&, const QString&) {
            return ste::MainWindow::EncryptionChoice::WithPassword;
        });
        fx.window.setVaultLocationChoiceCallback([](const QString&, const QString&) {
            return ste::MainWindow::VaultLocationChoice::CustomFolder;
        });
        fx.window.setSaveFileCallback(
            [&vaultPath](const QString&, const QString&, const QString&) { return vaultPath; });
        fx.window.setPasswordCallback(
            [&observedMode](ste::PasswordDialog::Mode mode, const QString&, const QString&) {
                observedMode = mode;
                return makePassphrase("secret-1234");
            });

        fx.window.mainToolbar()->newFileAction()->trigger();
        QTRY_COMPARE(vaultSpy.count(), 1);
        QCOMPARE(vaultSpy.at(0).at(0).toBool(), true);
        QCOMPARE(vaultSpy.at(0).at(1).toString(), vaultPath);
        QCOMPARE(observedMode, ste::PasswordDialog::Mode::Create);
        QCOMPARE(fx.window.activeDatabasePath(), vaultPath);
        QVERIFY(fx.window.isActiveDatabaseEncrypted());
        QVERIFY(QFileInfo::exists(vaultPath));
        QCOMPARE(fx.window.nodeTreeModel()->rowCount(), 1);
        QTRY_VERIFY(fx.window.sessionController()->activeNodeId().has_value());
        QTRY_VERIFY(
            fx.window.noteEditor()->toPlainText().contains(QStringLiteral("Simple Text Editor")));

        // Edit the note and leave it dirty to verify Save As flushes before saving.
        const QString expectedText = QStringLiteral("Vault lifecycle test content");
        fx.window.noteEditor()->setPlainText(expectedText);
        QTRY_VERIFY(fx.window.sessionController()->isDirty());

        // 2. Save As WITH password: flushes dirty edits and produces encrypted copy with new key.
        fx.window.setEncryptionChoiceCallback([](const QString&, const QString&) {
            return ste::MainWindow::EncryptionChoice::WithPassword;
        });
        fx.window.setPasswordCallback(
            [](ste::PasswordDialog::Mode, const QString&, const QString&) {
                return makePassphrase("copy-pass-56");
            });
        fx.window.setSaveFileCallback([&savedAsEncPath](const QString&, const QString&,
                                                        const QString&) { return savedAsEncPath; });
        fx.window.mainToolbar()->saveAsAction()->trigger();
        QTRY_COMPARE(exportSpy.count(), 1);
        QCOMPARE(exportSpy.at(0).at(0).toBool(), true);
        QCOMPARE(exportSpy.at(0).at(1).toString(), savedAsEncPath);
        QVERIFY(ste::SqliteConnection::isEncryptedDatabaseFile(savedAsEncPath));
        QTRY_VERIFY(!fx.window.sessionController()->isDirty());

        // 3. Save As WITHOUT password: produces plaintext copy.
        exportSpy.clear();
        fx.window.setEncryptionChoiceCallback([](const QString&, const QString&) {
            return ste::MainWindow::EncryptionChoice::WithoutPassword;
        });
        fx.window.setSaveFileCallback(
            [&savedAsPlainPath](const QString&, const QString&, const QString&) {
                return savedAsPlainPath;
            });
        fx.window.mainToolbar()->saveAsAction()->trigger();
        QTRY_COMPARE(exportSpy.count(), 1);
        QCOMPARE(exportSpy.at(0).at(0).toBool(), true);
        QVERIFY(!ste::SqliteConnection::isEncryptedDatabaseFile(savedAsPlainPath));

        // 4. Open File with wrong password -> retries with "Incorrect password" -> succeeds!
        vaultSpy.clear();
        int promptCount = 0;
        QString retryErrorMsg;
        fx.window.setOpenFileCallback(
            [&savedAsEncPath](const QString&, const QString&) { return savedAsEncPath; });
        fx.window.setPasswordCallback(
            [&](ste::PasswordDialog::Mode mode, const QString&, const QString& errorMessage) {
                observedMode = mode;
                ++promptCount;
                if (promptCount == 1) {
                    return makePassphrase("wrong-pass");
                }
                retryErrorMsg = errorMessage;
                return makePassphrase("copy-pass-56");
            });

        fx.window.mainToolbar()->openFileAction()->trigger();
        QTRY_COMPARE(vaultSpy.count(), 2);
        QCOMPARE(vaultSpy.at(0).at(0).toBool(), false);
        QCOMPARE(vaultSpy.at(1).at(0).toBool(), true);
        QCOMPARE(promptCount, 2);
        QCOMPARE(observedMode, ste::PasswordDialog::Mode::Open);
        QVERIFY(retryErrorMsg.contains(QStringLiteral("Incorrect password")));
        QCOMPARE(fx.window.activeDatabasePath(), savedAsEncPath);
        QCOMPARE(fx.window.nodeTreeModel()->rowCount(), 1);
        QTRY_COMPARE(fx.window.noteEditor()->toPlainText(), expectedText);

        // 5. Open plaintext Save As copy -> opens directly WITHOUT prompting for password!
        vaultSpy.clear();
        bool passwordPromptedForPlain = false;
        fx.window.setOpenFileCallback(
            [&savedAsPlainPath](const QString&, const QString&) { return savedAsPlainPath; });
        fx.window.setPasswordCallback(
            [&passwordPromptedForPlain](ste::PasswordDialog::Mode, const QString&, const QString&) {
                passwordPromptedForPlain = true;
                return makePassphrase("should-not-be-called");
            });

        fx.window.mainToolbar()->openFileAction()->trigger();
        QTRY_COMPARE(vaultSpy.count(), 1);
        QCOMPARE(vaultSpy.at(0).at(0).toBool(), true);
        QVERIFY(!passwordPromptedForPlain);
        QVERIFY(!fx.window.isActiveDatabaseEncrypted());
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
            [&passwordPrompted](ste::PasswordDialog::Mode, const QString&, const QString&) {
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
