#include "app/SessionController.h"
#include "app/SingleInstanceLock.h"
#include "models/NodeTreeModel.h"
#include "persistence/DatabaseRepository.h"
#include "persistence/DatabaseWorker.h"
#include "persistence/SqliteConnection.h"
#include "services/SpellChecker.h"
#include "ui/MainToolbar.h"
#include "ui/MainWindow.h"
#include "ui/NoteEditor.h"
#include "ui/SettingsDialog.h"
#include "utils/SecureBuffer.h"

#include <QAction>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLockFile>
#include <QMetaObject>
#include <QPushButton>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <memory>
#include <string_view>

namespace {

std::shared_ptr<ste::SecureBuffer> makePassphrase(std::string_view text) {
    auto buf = std::make_shared<ste::SecureBuffer>(text.size());
    buf->assign(text);
    return buf;
}

struct WorkerThreadGuard {
    QThread& thread;

    ~WorkerThreadGuard() {
        if (thread.isRunning()) {
            thread.quit();
            thread.wait(5000);
        }
    }
};

bool writeMiniDictionary(const QString& dirPath, const QString& locale, const QString& word) {
    QDir dir(dirPath);
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        return false;
    }

    QFile aff(dir.filePath(locale + QStringLiteral(".aff")));
    if (!aff.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    aff.write("SET UTF-8\n");
    aff.close();

    QFile dic(dir.filePath(locale + QStringLiteral(".dic")));
    if (!dic.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const QByteArray contents = QByteArrayLiteral("1\n") + word.toUtf8() + QByteArrayLiteral("\n");
    dic.write(contents);
    dic.close();
    return true;
}

} // namespace

class TestSettingsDialog : public QObject {
    Q_OBJECT

private slots:
    void dialogDisabledWhenNoVaultOpen();
    void dialogPasswordValidationAndHygiene();
    void dialogSpellLanguageSelectorAndArchHint();
    void dialogStorageControls();
    void dialogVerticalNavigationAndEditorPasteMode();
    void changePasswordEndToEnd();
    void encryptUnencryptedVaultInPlaceEndToEnd();
    void lockSessionFlushesClearsAndReleasesLock();
};

void TestSettingsDialog::dialogDisabledWhenNoVaultOpen() {
    ste::SettingsDialog::Options opts;
    opts.hasOpenDatabase = false;
    opts.isEncrypted = false;

    ste::SettingsDialog dialog(opts);
    QVERIFY(!dialog.isDatabaseOpen());
    QVERIFY(!dialog.isDatabaseEncrypted());
    QVERIFY(!dialog.newPasswordEdit()->isEnabled());
    QVERIFY(!dialog.confirmPasswordEdit()->isEnabled());
    QVERIFY(!dialog.applyPasswordButton()->isEnabled());
    QVERIFY(!dialog.lockSessionButton()->isEnabled());
    QCOMPARE(dialog.newPasswordEdit()->echoMode(), QLineEdit::Password);
    QCOMPARE(dialog.confirmPasswordEdit()->echoMode(), QLineEdit::Password);
    QVERIFY(dialog.securityActionTitle().contains(QStringLiteral("Encrypt vault"),
                                                  Qt::CaseInsensitive));

    // When open and encrypted, switches to Change Password and enables controls.
    dialog.setDatabaseState(true, true, QStringLiteral("/tmp/test.db"));
    QVERIFY(dialog.isDatabaseOpen());
    QVERIFY(dialog.isDatabaseEncrypted());
    QVERIFY(dialog.newPasswordEdit()->isEnabled());
    QVERIFY(dialog.confirmPasswordEdit()->isEnabled());
    QVERIFY(dialog.applyPasswordButton()->isEnabled());
    QVERIFY(dialog.lockSessionButton()->isEnabled());
    QCOMPARE(dialog.securityActionTitle(), QStringLiteral("Change Password"));
}

void TestSettingsDialog::dialogPasswordValidationAndHygiene() {
    ste::SettingsDialog::Options opts;
    opts.hasOpenDatabase = true;
    opts.isEncrypted = false;

    ste::SettingsDialog dialog(opts);
    QSignalSpy spy(&dialog, &ste::SettingsDialog::passwordChangeRequested);

    // Too short password is rejected and inputs are cleared immediately.
    dialog.newPasswordEdit()->setText(QStringLiteral("abc"));
    dialog.confirmPasswordEdit()->setText(QStringLiteral("abc"));
    dialog.applyPasswordButton()->click();
    QCOMPARE(spy.count(), 0);
    QVERIFY(dialog.newPasswordEdit()->text().isEmpty());
    QVERIFY(dialog.confirmPasswordEdit()->text().isEmpty());
    QVERIFY(!dialog.securityStatusLabel()->isHidden());
    QVERIFY(!dialog.securityStatusLabel()->text().isEmpty());

    // Too long password is rejected and inputs are cleared immediately.
    dialog.newPasswordEdit()->setText(QStringLiteral("12345678901234567"));
    dialog.confirmPasswordEdit()->setText(QStringLiteral("12345678901234567"));
    dialog.applyPasswordButton()->click();
    QCOMPARE(spy.count(), 0);
    QVERIFY(dialog.newPasswordEdit()->text().isEmpty());
    QVERIFY(dialog.confirmPasswordEdit()->text().isEmpty());

    // Mismatched confirmation is rejected and inputs are cleared.
    dialog.newPasswordEdit()->setText(QStringLiteral("abcd"));
    dialog.confirmPasswordEdit()->setText(QStringLiteral("wxyz"));
    dialog.applyPasswordButton()->click();
    QCOMPARE(spy.count(), 0);
    QVERIFY(dialog.newPasswordEdit()->text().isEmpty());
    QVERIFY(dialog.confirmPasswordEdit()->text().isEmpty());

    // Valid password emits SecureBuffer and clears QLineEdits immediately.
    dialog.newPasswordEdit()->setText(QStringLiteral("newpass9"));
    dialog.confirmPasswordEdit()->setText(QStringLiteral("newpass9"));
    dialog.applyPasswordButton()->click();
    QCOMPARE(spy.count(), 1);
    QVERIFY(dialog.newPasswordEdit()->text().isEmpty());
    QVERIFY(dialog.confirmPasswordEdit()->text().isEmpty());

    const auto buf = spy.at(0).at(0).value<std::shared_ptr<ste::SecureBuffer>>();
    QVERIFY(buf != nullptr);
    const auto span = buf->view();
    QCOMPARE(std::string_view(span.data(), span.size()), std::string_view("newpass9"));
    buf->clear();
}

void TestSettingsDialog::dialogSpellLanguageSelectorAndArchHint() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    QVERIFY(writeMiniDictionary(tempDir.path(), QStringLiteral("zz_alpha"),
                                QStringLiteral("alphaword")));
    QVERIFY(
        writeMiniDictionary(tempDir.path(), QStringLiteral("zz_beta"), QStringLiteral("betaword")));

    ste::SettingsDialog::Options opts;
    opts.extraDictionaryDirs = {tempDir.path()};
    opts.currentSpellLocale = QStringLiteral("zz_alpha");

    ste::SettingsDialog dialog(opts);
    QVERIFY(dialog.spellInstallHintLabel()->text().contains(QStringLiteral("pacman -S")));
    QVERIFY(dialog.spellInstallHintLabel()->text().contains(QStringLiteral("hunspell-en_us")));
    QVERIFY(dialog.spellInstallHintLabel()->text().contains(QStringLiteral("hunspell-pt_br")));

    QComboBox* combo = dialog.spellLanguageComboBox();
    QVERIFY(combo->isEnabled());
    const int alphaIdx = combo->findData(QStringLiteral("zz_alpha"));
    const int betaIdx = combo->findData(QStringLiteral("zz_beta"));
    QVERIFY(alphaIdx >= 0);
    QVERIFY(betaIdx >= 0);
    QCOMPARE(combo->currentIndex(), alphaIdx);

    QSignalSpy spellSpy(&dialog, &ste::SettingsDialog::spellLanguageSelected);
    combo->setCurrentIndex(betaIdx);
    QCOMPARE(spellSpy.count(), 1);
    QCOMPARE(spellSpy.at(0).at(0).toString(), QStringLiteral("zz_beta"));
    QVERIFY(spellSpy.at(0).at(1).toString().endsWith(QStringLiteral("zz_beta.aff")));
    QVERIFY(spellSpy.at(0).at(2).toString().endsWith(QStringLiteral("zz_beta.dic")));

    // MainWindow applies the selected dictionary directly to NoteEditor's SpellChecker.
    ste::MainWindow window;
    window.setSpellCheckLanguage(spellSpy.at(0).at(0).toString(), spellSpy.at(0).at(1).toString(),
                                 spellSpy.at(0).at(2).toString());
    QCOMPARE(window.selectedSpellLocale(), QStringLiteral("zz_beta"));
    QVERIFY(window.noteEditor()->spellChecker()->dicPath().endsWith(QStringLiteral("zz_beta.dic")));
    QVERIFY(!window.noteEditor()->spellChecker()->isWordMisspelled(QStringLiteral("betaword")));
    QVERIFY(window.noteEditor()->spellChecker()->isWordMisspelled(QStringLiteral("alphaword")));
}

void TestSettingsDialog::dialogStorageControls() {
    ste::SettingsDialog::Options opts;
    opts.trashRetentionDays = 45;
    opts.maxBackups = 1;

    ste::SettingsDialog dialog(opts);
    QCOMPARE(dialog.trashRetentionSpinBox()->minimum(), 0);
    QCOMPARE(dialog.trashRetentionSpinBox()->value(), 45);
    QCOMPARE(dialog.maxBackupsSpinBox()->minimum(), 0);
    QCOMPARE(dialog.maxBackupsSpinBox()->maximum(), 2);
    QCOMPARE(dialog.maxBackupsSpinBox()->value(), 1);

    QSignalSpy trashSpy(&dialog, &ste::SettingsDialog::trashRetentionDaysChanged);
    QSignalSpy backupSpy(&dialog, &ste::SettingsDialog::maxBackupsChanged);

    dialog.trashRetentionSpinBox()->setValue(0);
    dialog.maxBackupsSpinBox()->setValue(2);

    QCOMPARE(trashSpy.count(), 1);
    QCOMPARE(trashSpy.at(0).at(0).toInt(), 0);
    QCOMPARE(backupSpy.count(), 1);
    QCOMPARE(backupSpy.at(0).at(0).toInt(), 2);
}

void TestSettingsDialog::dialogVerticalNavigationAndEditorPasteMode() {
    ste::SettingsDialog::Options opts;
    opts.defaultPasteMode = ste::PasteMode::PlainText;

    ste::SettingsDialog dialog(opts);
    QListWidget* nav = dialog.navListWidget();
    QStackedWidget* stack = dialog.pagesStack();
    QVERIFY(nav != nullptr);
    QVERIFY(stack != nullptr);
    QCOMPARE(nav->count(), 4);
    QCOMPARE(stack->count(), 4);
    QCOMPARE(nav->currentRow(), static_cast<int>(ste::SettingsDialog::SecuritySection));
    QCOMPARE(stack->currentIndex(), static_cast<int>(ste::SettingsDialog::SecuritySection));

    // Clicking/selecting each section in the left rail switches the right stacked page.
    for (int i = 0; i < 4; ++i) {
        nav->setCurrentRow(i);
        QCOMPARE(stack->currentIndex(), i);
    }

    // Editor section exposes default paste mode selector and emits pasteModeChanged.
    dialog.selectSection(ste::SettingsDialog::EditorSection);
    QCOMPARE(stack->currentIndex(), static_cast<int>(ste::SettingsDialog::EditorSection));
    QComboBox* pasteCombo = dialog.pasteModeComboBox();
    QVERIFY(pasteCombo != nullptr);
    QCOMPARE(dialog.selectedPasteMode(), ste::PasteMode::PlainText);

    QSignalSpy pasteSpy(&dialog, &ste::SettingsDialog::pasteModeChanged);
    const int richIdx = pasteCombo->findData(static_cast<int>(ste::PasteMode::RichText));
    QVERIFY(richIdx >= 0);
    pasteCombo->setCurrentIndex(richIdx);
    QCOMPARE(pasteSpy.count(), 1);
    QCOMPARE(pasteSpy.at(0).at(0).value<ste::PasteMode>(), ste::PasteMode::RichText);
    QCOMPARE(dialog.selectedPasteMode(), ste::PasteMode::RichText);

    ste::MainWindow window;
    QCOMPARE(window.defaultPasteMode(), ste::PasteMode::PlainText);
    window.setDefaultPasteMode(ste::PasteMode::RichText);
    QCOMPARE(window.defaultPasteMode(), ste::PasteMode::RichText);
    QCOMPARE(window.noteEditor()->pasteMode(), ste::PasteMode::RichText);
}

void TestSettingsDialog::changePasswordEndToEnd() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString dbPath = tempDir.filePath(QStringLiteral("encrypted.db"));

    // Seed an encrypted database with known content.
    {
        ste::SqliteConnection conn;
        auto pass = makePassphrase("oldpass1");
        const auto openRes = conn.open(dbPath, *pass);
        QVERIFY2(openRes.ok(), qPrintable(openRes.error));
        ste::DatabaseRepository repo(conn);
        QVERIFY(repo.initializeSchema().ok());
        const auto created = repo.createNode(std::nullopt, 0, QStringLiteral("Secret Note"));
        QVERIFY(created.ok());
        QVERIFY(repo.saveNodeContent(*created.value, QStringLiteral("<p>Classified text</p>"),
                                     QStringLiteral("Classified text"))
                    .ok());
        conn.close();
    }

    QThread workerThread;
    ste::DatabaseWorker worker;
    worker.moveToThread(&workerThread);
    workerThread.start();
    WorkerThreadGuard threadGuard{workerThread};

    ste::MainWindow window;
    window.bindDatabaseWorker(&worker);
    window.setPasswordCallback([](ste::PasswordDialog::Mode, const QString&, const QString&) {
        return makePassphrase("oldpass1");
    });

    QSignalSpy openSpy(&window, &ste::MainWindow::vaultOpened);
    QMetaObject::invokeMethod(
        &window, [&window, &dbPath]() { window.openSettingsDialog(); }, Qt::DirectConnection);
    QVERIFY(window.settingsDialog() != nullptr);
    QVERIFY(!window.settingsDialog()->isDatabaseOpen());

    // Open vault via MainToolbar's Open File flow -> direct trigger of openExistingVault via
    // setOpenFileCallback.
    window.setOpenFileCallback([&dbPath](const QString&, const QString&) { return dbPath; });
    window.mainToolbar()->openFileAction()->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(openSpy.count(), 1, 5000);
    QVERIFY(openSpy.at(0).at(0).toBool());
    QVERIFY(window.isActiveDatabaseEncrypted());
    QVERIFY(window.settingsDialog()->isDatabaseOpen());
    QVERIFY(window.settingsDialog()->isDatabaseEncrypted());

    // Trigger settings action and change password through SettingsDialog.
    QSignalSpy pwdSpy(&window, &ste::MainWindow::passwordChanged);
    window.mainToolbar()->settingsAction()->trigger();
    window.settingsDialog()->newPasswordEdit()->setText(QStringLiteral("newpass2"));
    window.settingsDialog()->confirmPasswordEdit()->setText(QStringLiteral("newpass2"));
    window.settingsDialog()->applyPasswordButton()->click();

    QTRY_COMPARE_WITH_TIMEOUT(pwdSpy.count(), 1, 5000);
    QVERIFY2(pwdSpy.at(0).at(0).toBool(), qPrintable(pwdSpy.at(0).at(1).toString()));
    QVERIFY(window.isActiveDatabaseEncrypted());

    // Lock and verify worker closed the DB.
    window.lockSession();
    workerThread.quit();
    QVERIFY(workerThread.wait(5000));

    // Old password must fail; new password must open with intact data.
    {
        ste::SqliteConnection conn;
        auto oldPass = makePassphrase("oldpass1");
        QVERIFY(!conn.open(dbPath, *oldPass).ok());
    }
    {
        ste::SqliteConnection conn;
        auto newPass = makePassphrase("newpass2");
        const auto openRes = conn.open(dbPath, *newPass);
        QVERIFY2(openRes.ok(), qPrintable(openRes.error));
        ste::DatabaseRepository repo(conn);
        const auto nodes = repo.loadAllActiveNodes();
        QVERIFY(nodes.ok());
        QCOMPARE(nodes.value->size(), std::size_t{1});
        QCOMPARE(nodes.value->at(0).title, QStringLiteral("Secret Note"));
        const auto content = repo.loadNodeContent(nodes.value->at(0).id);
        QVERIFY(content.ok());
        QVERIFY(content.value->plainText.contains(QStringLiteral("Classified text")));
        conn.close();
    }
}

void TestSettingsDialog::encryptUnencryptedVaultInPlaceEndToEnd() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString dbPath = tempDir.filePath(QStringLiteral("plain.db"));

    {
        ste::SqliteConnection conn;
        const auto openRes = conn.openUnencrypted(dbPath);
        QVERIFY2(openRes.ok(), qPrintable(openRes.error));
        ste::DatabaseRepository repo(conn);
        QVERIFY(repo.initializeSchema().ok());
        const auto created = repo.createNode(std::nullopt, 0, QStringLiteral("Plain Note"));
        QVERIFY(created.ok());
        QVERIFY(repo.saveNodeContent(*created.value, QStringLiteral("<p>Migrate me</p>"),
                                     QStringLiteral("Migrate me"))
                    .ok());
        conn.close();
    }

    QThread workerThread;
    ste::DatabaseWorker worker;
    worker.moveToThread(&workerThread);
    workerThread.start();
    WorkerThreadGuard threadGuard{workerThread};

    ste::MainWindow window;
    window.bindDatabaseWorker(&worker);
    window.setOpenFileCallback([&dbPath](const QString&, const QString&) { return dbPath; });

    QSignalSpy openSpy(&window, &ste::MainWindow::vaultOpened);
    window.mainToolbar()->openFileAction()->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(openSpy.count(), 1, 5000);
    QVERIFY(openSpy.at(0).at(0).toBool());
    QVERIFY(!window.isActiveDatabaseEncrypted());

    window.mainToolbar()->settingsAction()->trigger();
    QVERIFY(window.settingsDialog() != nullptr);
    QVERIFY(window.settingsDialog()->securityActionTitle().contains(QStringLiteral("Encrypt vault"),
                                                                    Qt::CaseInsensitive));

    QSignalSpy pwdSpy(&window, &ste::MainWindow::passwordChanged);
    window.settingsDialog()->newPasswordEdit()->setText(QStringLiteral("vault99"));
    window.settingsDialog()->confirmPasswordEdit()->setText(QStringLiteral("vault99"));
    window.settingsDialog()->applyPasswordButton()->click();

    QTRY_COMPARE_WITH_TIMEOUT(pwdSpy.count(), 1, 5000);
    QVERIFY2(pwdSpy.at(0).at(0).toBool(), qPrintable(pwdSpy.at(0).at(1).toString()));
    QVERIFY(window.isActiveDatabaseEncrypted());
    QVERIFY(window.settingsDialog()->isDatabaseEncrypted());
    QCOMPARE(window.settingsDialog()->securityActionTitle(), QStringLiteral("Change Password"));

    window.lockSession();
    workerThread.quit();
    QVERIFY(workerThread.wait(5000));

    QVERIFY(ste::SqliteConnection::isEncryptedDatabaseFile(dbPath));
    {
        ste::SqliteConnection conn;
        auto pass = makePassphrase("vault99");
        const auto openRes = conn.open(dbPath, *pass);
        QVERIFY2(openRes.ok(), qPrintable(openRes.error));
        ste::DatabaseRepository repo(conn);
        const auto nodes = repo.loadAllActiveNodes();
        QVERIFY(nodes.ok());
        QCOMPARE(nodes.value->size(), std::size_t{1});
        QCOMPARE(nodes.value->at(0).title, QStringLiteral("Plain Note"));
        const auto content = repo.loadNodeContent(nodes.value->at(0).id);
        QVERIFY(content.ok());
        QVERIFY(content.value->plainText.contains(QStringLiteral("Migrate me")));
        conn.close();
    }
}

void TestSettingsDialog::lockSessionFlushesClearsAndReleasesLock() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString dbPath = tempDir.filePath(QStringLiteral("locktest.db"));

    {
        ste::SqliteConnection conn;
        const auto openRes = conn.openUnencrypted(dbPath);
        QVERIFY2(openRes.ok(), qPrintable(openRes.error));
        ste::DatabaseRepository repo(conn);
        QVERIFY(repo.initializeSchema().ok());
        const auto created = repo.createNode(std::nullopt, 0, QStringLiteral("Initial Title"));
        QVERIFY(created.ok());
        QVERIFY(repo.saveNodeContent(*created.value, QStringLiteral("<p>Initial body</p>"),
                                     QStringLiteral("Initial body"))
                    .ok());
        conn.close();
    }

    QThread workerThread;
    ste::DatabaseWorker worker;
    worker.moveToThread(&workerThread);
    workerThread.start();
    WorkerThreadGuard threadGuard{workerThread};

    ste::MainWindow window;
    window.bindDatabaseWorker(&worker);
    window.setOpenFileCallback([&dbPath](const QString&, const QString&) { return dbPath; });

    QSignalSpy openSpy(&window, &ste::MainWindow::vaultOpened);
    window.mainToolbar()->openFileAction()->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(openSpy.count(), 1, 5000);
    QVERIFY(openSpy.at(0).at(0).toBool());

    QTRY_VERIFY_WITH_TIMEOUT(
        window.noteEditor()->toPlainText().contains(QStringLiteral("Initial body")), 5000);

    // Edit the active note without waiting for auto-save.
    window.noteEditor()->setPlainText(QStringLiteral("Dirty text before lock"));
    QVERIFY(window.sessionController()->isDirty());

    // Another lock must fail while the session is open.
    {
        ste::SingleInstanceLock competing;
        QVERIFY(!competing.acquire(dbPath).ok());
    }

    QSignalSpy lockSpy(&window, &ste::MainWindow::sessionLocked);
    window.mainToolbar()->settingsAction()->trigger();
    window.settingsDialog()->lockSessionButton()->click();

    QCOMPARE(lockSpy.count(), 1);
    QVERIFY(window.activeDatabasePath().isEmpty());
    QCOMPARE(window.nodeTreeModel()->rowCount(), 0);
    QVERIFY(window.noteEditor()->toPlainText().isEmpty());
    QVERIFY(!window.settingsDialog()->isDatabaseOpen());
    QVERIFY(!window.settingsDialog()->lockSessionButton()->isEnabled());

    // SingleInstanceLock must be released immediately.
    {
        ste::SingleInstanceLock competing;
        const auto lockRes = competing.acquire(dbPath);
        QVERIFY2(lockRes.ok(), qPrintable(lockRes.error));
    }

    workerThread.quit();
    QVERIFY(workerThread.wait(5000));

    // Confirm dirty edit was flushed before the DB closed.
    {
        ste::SqliteConnection conn;
        const auto openRes = conn.openUnencrypted(dbPath);
        QVERIFY2(openRes.ok(), qPrintable(openRes.error));
        ste::DatabaseRepository repo(conn);
        const auto nodes = repo.loadAllActiveNodes();
        QVERIFY(nodes.ok());
        QCOMPARE(nodes.value->size(), std::size_t{1});
        const auto content = repo.loadNodeContent(nodes.value->at(0).id);
        QVERIFY(content.ok());
        QVERIFY(content.value->plainText.contains(QStringLiteral("Dirty text before lock")));
        conn.close();
    }
}

QTEST_MAIN(TestSettingsDialog)
#include "test_settings_dialog.moc"
