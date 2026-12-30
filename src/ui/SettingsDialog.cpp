#include "ui/SettingsDialog.h"

#include "ui/PasswordDialog.h"
#include "utils/SecureBuffer.h"

#include <QByteArray>
#include <QCloseEvent>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <string_view>

namespace ste {

SettingsDialog::SettingsDialog(const Options& options, QWidget* parent)
    : QDialog(parent), m_hasOpenDatabase(options.hasOpenDatabase),
      m_isEncrypted(options.isEncrypted), m_activeDbPath(options.activeDatabasePath) {
    setModal(true);
    setWindowTitle(tr("Settings"));
    setMinimumWidth(460);
    setupUi(options);
    applyDarkStyle();
    updateSecurityStateUi();
}

SettingsDialog::~SettingsDialog() {
    clearPasswordInputs();
}

void SettingsDialog::setupUi(const Options& options) {
    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(16, 16, 16, 16);
    rootLayout->setSpacing(12);

    // ------------------------------------------------------------------
    // Security section (Encrypt Vault / Change Password + Lock Session)
    // ------------------------------------------------------------------
    m_securityGroup = new QGroupBox(tr("Security"), this);
    auto* securityLayout = new QVBoxLayout(m_securityGroup);
    securityLayout->setContentsMargins(12, 14, 12, 12);
    securityLayout->setSpacing(8);

    m_vaultStatusLabel = new QLabel(m_securityGroup);
    m_vaultStatusLabel->setWordWrap(true);
    m_vaultStatusLabel->setObjectName(QStringLiteral("settingsVaultStatusLabel"));
    securityLayout->addWidget(m_vaultStatusLabel);

    m_passwordModeLabel = new QLabel(m_securityGroup);
    m_passwordModeLabel->setObjectName(QStringLiteral("settingsPasswordModeLabel"));
    securityLayout->addWidget(m_passwordModeLabel);

    auto* passwordForm = new QFormLayout();
    passwordForm->setHorizontalSpacing(10);
    passwordForm->setVerticalSpacing(6);

    m_newPasswordEdit = new QLineEdit(m_securityGroup);
    m_newPasswordEdit->setObjectName(QStringLiteral("settingsNewPasswordEdit"));
    m_newPasswordEdit->setEchoMode(QLineEdit::Password);
    m_newPasswordEdit->setPlaceholderText(tr("%1–%2 characters")
                                              .arg(PasswordDialog::kMinPasswordLength)
                                              .arg(PasswordDialog::kMaxPasswordLength));
    passwordForm->addRow(tr("New password:"), m_newPasswordEdit);

    m_confirmPasswordEdit = new QLineEdit(m_securityGroup);
    m_confirmPasswordEdit->setObjectName(QStringLiteral("settingsConfirmPasswordEdit"));
    m_confirmPasswordEdit->setEchoMode(QLineEdit::Password);
    m_confirmPasswordEdit->setPlaceholderText(tr("Repeat new password"));
    passwordForm->addRow(tr("Confirm password:"), m_confirmPasswordEdit);

    securityLayout->addLayout(passwordForm);

    m_securityStatusLabel = new QLabel(m_securityGroup);
    m_securityStatusLabel->setObjectName(QStringLiteral("settingsSecurityStatusLabel"));
    m_securityStatusLabel->setWordWrap(true);
    m_securityStatusLabel->hide();
    securityLayout->addWidget(m_securityStatusLabel);

    auto* securityButtons = new QHBoxLayout();
    securityButtons->setSpacing(8);

    m_applyPasswordButton = new QPushButton(m_securityGroup);
    m_applyPasswordButton->setObjectName(QStringLiteral("settingsApplyPasswordButton"));
    connect(m_applyPasswordButton, &QPushButton::clicked, this,
            &SettingsDialog::handleApplyPasswordClicked);
    securityButtons->addWidget(m_applyPasswordButton);

    securityButtons->addStretch();

    m_lockSessionButton = new QPushButton(tr("Lock Session"), m_securityGroup);
    m_lockSessionButton->setObjectName(QStringLiteral("settingsLockSessionButton"));
    connect(m_lockSessionButton, &QPushButton::clicked, this, [this]() {
        clearPasswordInputs();
        emit lockSessionRequested();
    });
    securityButtons->addWidget(m_lockSessionButton);

    securityLayout->addLayout(securityButtons);
    rootLayout->addWidget(m_securityGroup);

    // ------------------------------------------------------------------
    // Spell Check section (installed Hunspell dictionaries + Arch guide)
    // ------------------------------------------------------------------
    auto* spellGroup = new QGroupBox(tr("Spell Check"), this);
    auto* spellLayout = new QVBoxLayout(spellGroup);
    spellLayout->setContentsMargins(12, 14, 12, 12);
    spellLayout->setSpacing(8);

    auto* spellForm = new QFormLayout();
    spellForm->setHorizontalSpacing(10);
    m_spellLanguageCombo = new QComboBox(spellGroup);
    m_spellLanguageCombo->setObjectName(QStringLiteral("settingsSpellLanguageCombo"));
    connect(m_spellLanguageCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &SettingsDialog::handleSpellLanguageChanged);
    spellForm->addRow(tr("Language:"), m_spellLanguageCombo);
    spellLayout->addLayout(spellForm);

    m_spellInstallHintLabel =
        new QLabel(tr("To install additional offline dictionaries on Arch Linux:\n"
                      "sudo pacman -S hunspell-en_us hunspell-pt_br"),
                   spellGroup);
    m_spellInstallHintLabel->setObjectName(QStringLiteral("settingsSpellInstallHintLabel"));
    m_spellInstallHintLabel->setWordWrap(true);
    spellLayout->addWidget(m_spellInstallHintLabel);

    populateDictionaries(options.extraDictionaryDirs, options.currentSpellLocale);
    rootLayout->addWidget(spellGroup);

    // ------------------------------------------------------------------
    // Storage & Backups section (ADR 0004, FR-26)
    // ------------------------------------------------------------------
    auto* storageGroup = new QGroupBox(tr("Storage & Backups"), this);
    auto* storageForm = new QFormLayout(storageGroup);
    storageForm->setContentsMargins(12, 14, 12, 12);
    storageForm->setHorizontalSpacing(10);
    storageForm->setVerticalSpacing(8);

    m_trashRetentionSpinBox = new QSpinBox(storageGroup);
    m_trashRetentionSpinBox->setObjectName(QStringLiteral("settingsTrashRetentionSpinBox"));
    m_trashRetentionSpinBox->setRange(0, 3650);
    m_trashRetentionSpinBox->setSpecialValueText(tr("0 days (Infinite)"));
    m_trashRetentionSpinBox->setSuffix(tr(" days"));
    m_trashRetentionSpinBox->setValue(std::clamp(options.trashRetentionDays, 0, 3650));
    connect(m_trashRetentionSpinBox, &QSpinBox::valueChanged, this,
            &SettingsDialog::trashRetentionDaysChanged);
    storageForm->addRow(tr("Trash retention:"), m_trashRetentionSpinBox);

    m_maxBackupsSpinBox = new QSpinBox(storageGroup);
    m_maxBackupsSpinBox->setObjectName(QStringLiteral("settingsMaxBackupsSpinBox"));
    m_maxBackupsSpinBox->setRange(0, 2);
    m_maxBackupsSpinBox->setSpecialValueText(tr("0 (Disabled)"));
    m_maxBackupsSpinBox->setValue(std::clamp(options.maxBackups, 0, 2));
    connect(m_maxBackupsSpinBox, &QSpinBox::valueChanged, this, &SettingsDialog::maxBackupsChanged);
    storageForm->addRow(tr("Backups on close:"), m_maxBackupsSpinBox);

    rootLayout->addWidget(storageGroup);

    // ------------------------------------------------------------------
    // Footer
    // ------------------------------------------------------------------
    auto* footerLayout = new QHBoxLayout();
    footerLayout->addStretch();
    auto* closeButton = new QPushButton(tr("Close"), this);
    closeButton->setObjectName(QStringLiteral("settingsCloseButton"));
    connect(closeButton, &QPushButton::clicked, this, &SettingsDialog::close);
    footerLayout->addWidget(closeButton);
    rootLayout->addLayout(footerLayout);
}

void SettingsDialog::applyDarkStyle() {
    setStyleSheet(
        QStringLiteral("QDialog { background-color: #000000; color: #FFFFFF; }"
                       "QGroupBox {"
                       "  background-color: #0D0D0D;"
                       "  color: #FFFFFF;"
                       "  border: 1px solid #2A2A2A;"
                       "  border-radius: 4px;"
                       "  margin-top: 8px;"
                       "  font-weight: bold;"
                       "}"
                       "QGroupBox::title {"
                       "  subcontrol-origin: margin;"
                       "  left: 10px;"
                       "  padding: 0 4px;"
                       "  color: #E0E0E0;"
                       "}"
                       "QLabel { color: #E0E0E0; font-weight: normal; }"
                       "QLabel#settingsPasswordModeLabel { color: #FFFFFF; font-weight: bold; }"
                       "QLabel#settingsSpellInstallHintLabel { color: #9E9E9E; font-size: 11px; }"
                       "QLineEdit, QComboBox, QSpinBox {"
                       "  background-color: #121212;"
                       "  color: #FFFFFF;"
                       "  border: 1px solid #333333;"
                       "  border-radius: 3px;"
                       "  padding: 4px 8px;"
                       "}"
                       "QLineEdit:focus, QComboBox:focus, QSpinBox:focus {"
                       "  border: 1px solid #666666;"
                       "}"
                       "QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled {"
                       "  background-color: #0A0A0A;"
                       "  color: #666666;"
                       "  border: 1px solid #222222;"
                       "}"
                       "QComboBox QAbstractItemView {"
                       "  background-color: #0D0D0D;"
                       "  color: #FFFFFF;"
                       "  selection-background-color: #2A2A2A;"
                       "  border: 1px solid #333333;"
                       "}"
                       "QPushButton {"
                       "  background-color: #1A1A1A;"
                       "  color: #FFFFFF;"
                       "  border: 1px solid #333333;"
                       "  border-radius: 3px;"
                       "  padding: 6px 14px;"
                       "}"
                       "QPushButton:hover { background-color: #2A2A2A; }"
                       "QPushButton:disabled {"
                       "  background-color: #0E0E0E;"
                       "  color: #5E5E5E;"
                       "  border: 1px solid #222222;"
                       "}"));
}

void SettingsDialog::populateDictionaries(const QStringList& extraDictionaryDirs,
                                          const QString& preferredLocale) {
    m_populatingDictionaries = true;
    m_dictionaries = SpellChecker::discoverSystemDictionaries(extraDictionaryDirs);
    m_spellLanguageCombo->clear();

    if (m_dictionaries.empty()) {
        m_spellLanguageCombo->addItem(tr("No dictionaries installed"), QString{});
        m_spellLanguageCombo->setEnabled(false);
        m_populatingDictionaries = false;
        return;
    }

    int selectedIndex = 0;
    for (std::size_t i = 0; i < m_dictionaries.size(); ++i) {
        const DictionaryInfo& info = m_dictionaries[i];
        m_spellLanguageCombo->addItem(info.locale, info.locale);
        if (!preferredLocale.isEmpty() &&
            info.locale.compare(preferredLocale, Qt::CaseInsensitive) == 0) {
            selectedIndex = static_cast<int>(i);
        }
    }

    m_spellLanguageCombo->setEnabled(true);
    m_spellLanguageCombo->setCurrentIndex(selectedIndex);
    m_populatingDictionaries = false;
}

void SettingsDialog::refreshDictionaries(const QStringList& extraDictionaryDirs,
                                         const QString& preferredLocale) {
    populateDictionaries(extraDictionaryDirs, preferredLocale);
}

void SettingsDialog::setDatabaseState(bool hasOpenDatabase, bool isEncrypted,
                                      const QString& activeDatabasePath) {
    m_hasOpenDatabase = hasOpenDatabase;
    m_isEncrypted = hasOpenDatabase && isEncrypted;
    m_activeDbPath = hasOpenDatabase ? activeDatabasePath : QString{};
    updateSecurityStateUi();
}

void SettingsDialog::updateSecurityStateUi() {
    if (!m_hasOpenDatabase) {
        m_vaultStatusLabel->setText(tr("No notebook database is currently open."));
        m_passwordModeLabel->setText(tr("Encrypt vault with password"));
        m_applyPasswordButton->setText(tr("Encrypt Vault"));
    } else if (!m_isEncrypted) {
        m_vaultStatusLabel->setText(
            m_activeDbPath.isEmpty()
                ? tr("Current notebook is unencrypted.")
                : tr("Current notebook is unencrypted (%1).").arg(m_activeDbPath));
        m_passwordModeLabel->setText(tr("Encrypt vault with password"));
        m_applyPasswordButton->setText(tr("Encrypt Vault"));
    } else {
        m_vaultStatusLabel->setText(
            m_activeDbPath.isEmpty()
                ? tr("Current notebook is encrypted.")
                : tr("Current notebook is encrypted (%1).").arg(m_activeDbPath));
        m_passwordModeLabel->setText(tr("Change Password"));
        m_applyPasswordButton->setText(tr("Change Password"));
    }

    m_newPasswordEdit->setEnabled(m_hasOpenDatabase);
    m_confirmPasswordEdit->setEnabled(m_hasOpenDatabase);
    m_applyPasswordButton->setEnabled(m_hasOpenDatabase);
    m_lockSessionButton->setEnabled(m_hasOpenDatabase);
}

void SettingsDialog::setSecurityStatus(const QString& message, bool isError) {
    if (message.trimmed().isEmpty()) {
        m_securityStatusLabel->clear();
        m_securityStatusLabel->hide();
        return;
    }

    const QString color = isError ? QStringLiteral("#E05252") : QStringLiteral("#66BB6A");
    m_securityStatusLabel->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(color));
    m_securityStatusLabel->setText(message);
    m_securityStatusLabel->show();
}

void SettingsDialog::clearPasswordInputs() {
    if (m_newPasswordEdit != nullptr) {
        m_newPasswordEdit->clear();
    }
    if (m_confirmPasswordEdit != nullptr) {
        m_confirmPasswordEdit->clear();
    }
}

void SettingsDialog::handleApplyPasswordClicked() {
    if (!m_hasOpenDatabase) {
        clearPasswordInputs();
        return;
    }

    const QString password = m_newPasswordEdit->text();
    const QString confirm = m_confirmPasswordEdit->text();

    if (password.size() < PasswordDialog::kMinPasswordLength ||
        password.size() > PasswordDialog::kMaxPasswordLength) {
        clearPasswordInputs();
        setSecurityStatus(tr("Password must be between %1 and %2 characters.")
                              .arg(PasswordDialog::kMinPasswordLength)
                              .arg(PasswordDialog::kMaxPasswordLength),
                          true);
        return;
    }

    if (password != confirm) {
        clearPasswordInputs();
        setSecurityStatus(tr("Passwords do not match."), true);
        return;
    }

    QByteArray utf8 = password.toUtf8();
    auto passphrase = std::make_shared<SecureBuffer>(static_cast<std::size_t>(utf8.size()));
    passphrase->assign(std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())));
    utf8.fill('\0');
    utf8.clear();
    clearPasswordInputs();

    setSecurityStatus(tr("Updating database password..."), false);
    emit passwordChangeRequested(std::move(passphrase));
}

void SettingsDialog::handleSpellLanguageChanged(int index) {
    if (m_populatingDictionaries || index < 0 ||
        static_cast<std::size_t>(index) >= m_dictionaries.size()) {
        return;
    }

    const DictionaryInfo& info = m_dictionaries[static_cast<std::size_t>(index)];
    emit spellLanguageSelected(info.locale, info.affPath, info.dicPath);
}

void SettingsDialog::closeEvent(QCloseEvent* event) {
    clearPasswordInputs();
    QDialog::closeEvent(event);
}

bool SettingsDialog::isDatabaseOpen() const noexcept {
    return m_hasOpenDatabase;
}

bool SettingsDialog::isDatabaseEncrypted() const noexcept {
    return m_isEncrypted;
}

QString SettingsDialog::selectedSpellLocale() const {
    return m_spellLanguageCombo != nullptr ? m_spellLanguageCombo->currentData().toString()
                                           : QString{};
}

int SettingsDialog::trashRetentionDays() const {
    return m_trashRetentionSpinBox != nullptr ? m_trashRetentionSpinBox->value() : 0;
}

int SettingsDialog::maxBackups() const {
    return m_maxBackupsSpinBox != nullptr ? m_maxBackupsSpinBox->value() : 0;
}

QString SettingsDialog::securityActionTitle() const {
    return m_passwordModeLabel != nullptr ? m_passwordModeLabel->text() : QString{};
}

QPushButton* SettingsDialog::applyPasswordButton() const noexcept {
    return m_applyPasswordButton;
}

QPushButton* SettingsDialog::lockSessionButton() const noexcept {
    return m_lockSessionButton;
}

QComboBox* SettingsDialog::spellLanguageComboBox() const noexcept {
    return m_spellLanguageCombo;
}

QLabel* SettingsDialog::spellInstallHintLabel() const noexcept {
    return m_spellInstallHintLabel;
}

QSpinBox* SettingsDialog::trashRetentionSpinBox() const noexcept {
    return m_trashRetentionSpinBox;
}

QSpinBox* SettingsDialog::maxBackupsSpinBox() const noexcept {
    return m_maxBackupsSpinBox;
}

QLineEdit* SettingsDialog::newPasswordEdit() const noexcept {
    return m_newPasswordEdit;
}

QLineEdit* SettingsDialog::confirmPasswordEdit() const noexcept {
    return m_confirmPasswordEdit;
}

QLabel* SettingsDialog::securityStatusLabel() const noexcept {
    return m_securityStatusLabel;
}

} // namespace ste
