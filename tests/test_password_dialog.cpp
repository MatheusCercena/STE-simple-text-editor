#include "ui/PasswordDialog.h"
#include "utils/SecureBuffer.h"

#include <QLineEdit>
#include <QTest>

#include <string>

class TestPasswordDialog : public QObject {
    Q_OBJECT

private slots:
    void openModeMasksInputAndAcceptsNonEmpty();
    void createModeMasksInputsAndValidatesBoundsAndMatch();
    void rejectWipesInputsAndReturnsNullPassphrase();
};

void TestPasswordDialog::openModeMasksInputAndAcceptsNonEmpty() {
    ste::PasswordDialog dialog(ste::PasswordDialog::Mode::Open);
    QCOMPARE(dialog.mode(), ste::PasswordDialog::Mode::Open);

    auto* passwordEdit = dialog.findChild<QLineEdit*>(QStringLiteral("passwordEdit"));
    auto* confirmEdit = dialog.findChild<QLineEdit*>(QStringLiteral("confirmEdit"));
    QVERIFY(passwordEdit != nullptr);
    QVERIFY(confirmEdit == nullptr);
    QCOMPARE(passwordEdit->echoMode(), QLineEdit::Password);
    QVERIFY(passwordEdit->minimumHeight() >= 34);

    // Custom error message (e.g. incorrect password retry) is shown visibly.
    dialog.setErrorMessage(QStringLiteral("Incorrect password. Please try again."));
    QCOMPARE(dialog.errorText(), QStringLiteral("Incorrect password. Please try again."));

    // Empty password rejected.
    dialog.accept();
    QVERIFY(dialog.result() != QDialog::Accepted);
    QVERIFY(!dialog.errorText().isEmpty());
    QVERIFY(dialog.takePassphrase() == nullptr);

    // Non-empty password accepted and wiped from QLineEdit.
    passwordEdit->setText(QStringLiteral("mysecret"));
    dialog.accept();
    QCOMPARE(dialog.result(), QDialog::Accepted);
    QVERIFY(passwordEdit->text().isEmpty());

    auto pass = dialog.takePassphrase();
    QVERIFY(pass != nullptr);
    const auto span = pass->view();
    QCOMPARE(std::string(span.data(), span.size()), std::string("mysecret"));
    QVERIFY(dialog.takePassphrase() == nullptr);
}

void TestPasswordDialog::createModeMasksInputsAndValidatesBoundsAndMatch() {
    ste::PasswordDialog dialog(ste::PasswordDialog::Mode::Create);
    QCOMPARE(dialog.mode(), ste::PasswordDialog::Mode::Create);

    auto* passwordEdit = dialog.findChild<QLineEdit*>(QStringLiteral("passwordEdit"));
    auto* confirmEdit = dialog.findChild<QLineEdit*>(QStringLiteral("confirmEdit"));
    QVERIFY(passwordEdit != nullptr);
    QVERIFY(confirmEdit != nullptr);
    QCOMPARE(passwordEdit->echoMode(), QLineEdit::Password);
    QCOMPARE(confirmEdit->echoMode(), QLineEdit::Password);
    QVERIFY(passwordEdit->minimumHeight() >= 34);
    QVERIFY(confirmEdit->minimumHeight() >= 34);

    // Ensure vertical separation between Password and Confirm inputs so borders never touch.
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QApplication::processEvents();
    const int gap = confirmEdit->geometry().top() - passwordEdit->geometry().bottom();
    QVERIFY2(gap >= 10, qPrintable(QStringLiteral("Expected >= 10px gap, got %1").arg(gap)));

    // Too short (< 4 characters).
    passwordEdit->setText(QStringLiteral("abc"));
    confirmEdit->setText(QStringLiteral("abc"));
    dialog.accept();
    QVERIFY(dialog.result() != QDialog::Accepted);
    QVERIFY(!dialog.errorText().isEmpty());

    // Too long (> 16 characters).
    passwordEdit->setText(QStringLiteral("12345678901234567"));
    confirmEdit->setText(QStringLiteral("12345678901234567"));
    dialog.accept();
    QVERIFY(dialog.result() != QDialog::Accepted);
    QVERIFY(!dialog.errorText().isEmpty());

    // Confirmation mismatch.
    passwordEdit->setText(QStringLiteral("abcd"));
    confirmEdit->setText(QStringLiteral("abce"));
    dialog.accept();
    QVERIFY(dialog.result() != QDialog::Accepted);
    QVERIFY(!dialog.errorText().isEmpty());

    // Valid minimum length (4 characters).
    passwordEdit->setText(QStringLiteral("abcd"));
    confirmEdit->setText(QStringLiteral("abcd"));
    dialog.accept();
    QCOMPARE(dialog.result(), QDialog::Accepted);
    QVERIFY(passwordEdit->text().isEmpty());
    QVERIFY(confirmEdit->text().isEmpty());

    auto minPass = dialog.takePassphrase();
    QVERIFY(minPass != nullptr);
    QCOMPARE(std::string(minPass->view().data(), minPass->view().size()), std::string("abcd"));

    // Valid maximum length (16 characters) on a fresh dialog.
    ste::PasswordDialog maxDialog(ste::PasswordDialog::Mode::Create);
    auto* maxPassEdit = maxDialog.findChild<QLineEdit*>(QStringLiteral("passwordEdit"));
    auto* maxConfirmEdit = maxDialog.findChild<QLineEdit*>(QStringLiteral("confirmEdit"));
    QVERIFY(maxPassEdit != nullptr);
    QVERIFY(maxConfirmEdit != nullptr);
    maxPassEdit->setText(QStringLiteral("1234567890123456"));
    maxConfirmEdit->setText(QStringLiteral("1234567890123456"));
    maxDialog.accept();
    QCOMPARE(maxDialog.result(), QDialog::Accepted);
    QVERIFY(maxPassEdit->text().isEmpty());
    QVERIFY(maxConfirmEdit->text().isEmpty());

    auto maxPass = maxDialog.takePassphrase();
    QVERIFY(maxPass != nullptr);
    QCOMPARE(std::string(maxPass->view().data(), maxPass->view().size()),
             std::string("1234567890123456"));
}

void TestPasswordDialog::rejectWipesInputsAndReturnsNullPassphrase() {
    ste::PasswordDialog dialog(ste::PasswordDialog::Mode::Create);
    auto* passwordEdit = dialog.findChild<QLineEdit*>(QStringLiteral("passwordEdit"));
    auto* confirmEdit = dialog.findChild<QLineEdit*>(QStringLiteral("confirmEdit"));
    QVERIFY(passwordEdit != nullptr);
    QVERIFY(confirmEdit != nullptr);

    passwordEdit->setText(QStringLiteral("temp1234"));
    confirmEdit->setText(QStringLiteral("temp1234"));
    dialog.reject();

    QCOMPARE(dialog.result(), QDialog::Rejected);
    QVERIFY(passwordEdit->text().isEmpty());
    QVERIFY(confirmEdit->text().isEmpty());
    QVERIFY(dialog.takePassphrase() == nullptr);
}

QTEST_MAIN(TestPasswordDialog)
#include "test_password_dialog.moc"
