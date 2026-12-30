#include "ui/PasswordDialog.h"

#include "utils/SecureBuffer.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include <openssl/crypto.h>

#include <string_view>
#include <utility>

namespace ste {

PasswordDialog::PasswordDialog(Mode mode, QWidget* parent) : QDialog(parent), m_mode(mode) {
    setModal(true);
    setupUi();
    applyDarkStyle();
}

PasswordDialog::~PasswordDialog() {
    clearInputs();
    if (m_passphrase) {
        m_passphrase->clear();
    }
}

PasswordDialog::Mode PasswordDialog::mode() const noexcept {
    return m_mode;
}

QString PasswordDialog::errorText() const {
    return m_errorLabel ? m_errorLabel->text() : QString{};
}

void PasswordDialog::setErrorMessage(const QString& message) {
    showError(message);
}

std::shared_ptr<SecureBuffer> PasswordDialog::takePassphrase() {
    return std::move(m_passphrase);
}

void PasswordDialog::setupUi() {
    setWindowTitle(m_mode == Mode::Create ? QStringLiteral("Create Encrypted Vault")
                                          : QStringLiteral("Open Encrypted Vault"));
    setMinimumWidth(360);

    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(20, 20, 20, 20);
    mainLayout->setSpacing(14);

    auto* promptLabel = new QLabel(
        m_mode == Mode::Create
            ? QStringLiteral("Choose a password (4 to 16 characters) to encrypt this vault:")
            : QStringLiteral("Enter the vault password to unlock your notebook:"),
        this);
    promptLabel->setWordWrap(true);
    mainLayout->addWidget(promptLabel);

    auto* formLayout = new QFormLayout();
    formLayout->setHorizontalSpacing(12);
    formLayout->setVerticalSpacing(14);
    formLayout->setContentsMargins(0, 4, 0, 8);

    m_passwordEdit = new QLineEdit(this);
    m_passwordEdit->setObjectName(QStringLiteral("passwordEdit"));
    m_passwordEdit->setEchoMode(QLineEdit::Password);
    m_passwordEdit->setPlaceholderText(QStringLiteral("Password"));
    m_passwordEdit->setMinimumHeight(38);
    formLayout->addRow(QStringLiteral("Password:"), m_passwordEdit);

    if (m_mode == Mode::Create) {
        m_confirmEdit = new QLineEdit(this);
        m_confirmEdit->setObjectName(QStringLiteral("confirmEdit"));
        m_confirmEdit->setEchoMode(QLineEdit::Password);
        m_confirmEdit->setPlaceholderText(QStringLiteral("Confirm password"));
        m_confirmEdit->setMinimumHeight(38);
        formLayout->addRow(QStringLiteral("Confirm:"), m_confirmEdit);
    }

    mainLayout->addLayout(formLayout);

    m_errorLabel = new QLabel(this);
    m_errorLabel->setObjectName(QStringLiteral("errorLabel"));
    m_errorLabel->setWordWrap(true);
    m_errorLabel->setVisible(false);
    mainLayout->addWidget(m_errorLabel);

    m_buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_buttonBox->setObjectName(QStringLiteral("buttonBox"));
    if (auto* okButton = m_buttonBox->button(QDialogButtonBox::Ok)) {
        okButton->setText(m_mode == Mode::Create ? QStringLiteral("Create")
                                                 : QStringLiteral("Unlock"));
        okButton->setDefault(true);
    }
    mainLayout->addWidget(m_buttonBox);

    connect(m_buttonBox, &QDialogButtonBox::accepted, this, &PasswordDialog::accept);
    connect(m_buttonBox, &QDialogButtonBox::rejected, this, &PasswordDialog::reject);

    m_passwordEdit->setFocus();
}

void PasswordDialog::applyDarkStyle() {
    setStyleSheet(QStringLiteral(
        "QDialog { background-color: #000000; color: #FFFFFF; }"
        "QLabel { color: #E0E0E0; }"
        "QLabel#errorLabel { color: #FF5555; }"
        "QLineEdit { background-color: #121212; color: #FFFFFF; border: 1px solid #333333; "
        "padding: 4px 10px; border-radius: 3px; }"
        "QLineEdit:focus { border: 1px solid #666666; }"
        "QPushButton { background-color: #1A1A1A; color: #FFFFFF; border: 1px solid #333333; "
        "padding: 6px 14px; border-radius: 3px; }"
        "QPushButton:hover { background-color: #2A2A2A; }"
        "QPushButton:pressed { background-color: #333333; }"));
}

void PasswordDialog::clearInputs() {
    if (m_passwordEdit) {
        m_passwordEdit->clear();
    }
    if (m_confirmEdit) {
        m_confirmEdit->clear();
    }
}

void PasswordDialog::showError(const QString& message) {
    if (m_errorLabel) {
        m_errorLabel->setText(message);
        m_errorLabel->setVisible(!message.isEmpty());
    }
}

void PasswordDialog::accept() {
    QString password = m_passwordEdit ? m_passwordEdit->text() : QString{};
    QString confirm = m_confirmEdit ? m_confirmEdit->text() : QString{};

    const auto wipeLocals = [&]() {
        password.fill(QChar(u'\0'));
        password.clear();
        confirm.fill(QChar(u'\0'));
        confirm.clear();
    };

    if (m_mode == Mode::Open) {
        if (password.isEmpty()) {
            wipeLocals();
            showError(QStringLiteral("Password cannot be empty."));
            return;
        }
    } else {
        const qsizetype length = password.size();
        if (length < kMinPasswordLength || length > kMaxPasswordLength) {
            wipeLocals();
            showError(QStringLiteral("Password must be between 4 and 16 characters."));
            return;
        }
        if (password != confirm) {
            wipeLocals();
            showError(QStringLiteral("Passwords do not match."));
            return;
        }
    }

    QByteArray utf8 = password.toUtf8();
    const auto byteLen = static_cast<std::size_t>(utf8.size());
    auto buffer = std::make_shared<SecureBuffer>(byteLen);
    buffer->assign(std::string_view(utf8.constData(), byteLen));

    if (!utf8.isEmpty()) {
        OPENSSL_cleanse(utf8.data(), byteLen);
    }
    utf8.clear();
    wipeLocals();

    m_passphrase = std::move(buffer);
    showError(QString{});
    clearInputs();
    QDialog::accept();
}

void PasswordDialog::reject() {
    if (m_passphrase) {
        m_passphrase->clear();
        m_passphrase.reset();
    }
    clearInputs();
    QDialog::reject();
}

} // namespace ste
