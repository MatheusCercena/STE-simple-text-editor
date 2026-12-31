#include "ui/SettingsDialog.h"

#include "ui/PasswordDialog.h"
#include "utils/SecureBuffer.h"

#include <QAbstractItemView>
#include <QByteArray>
#include <QCloseEvent>
#include <QComboBox>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <string_view>

namespace ste {

namespace {

constexpr int kNavListWidthPx = 168;
constexpr int kMinDialogWidthPx = 620;
constexpr int kMinDialogHeightPx = 360;

QWidget* makeSectionHeader(const QString& title, QWidget* parent) {
    auto* container = new QWidget(parent);
    auto* layout = new QVBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 6);
    layout->setSpacing(6);

    auto* heading = new QLabel(title, container);
    heading->setObjectName(QStringLiteral("settingsSectionHeading"));
    layout->addWidget(heading);

    auto* divider = new QFrame(container);
    divider->setFrameShape(QFrame::HLine);
    divider->setFrameShadow(QFrame::Plain);
    divider->setObjectName(QStringLiteral("settingsSectionDivider"));
    layout->addWidget(divider);

    return container;
}

} // namespace

SettingsDialog::SettingsDialog(const Options& options, QWidget* parent)
    : QDialog(parent), m_hasOpenDatabase(options.hasOpenDatabase),
      m_isEncrypted(options.isEncrypted), m_activeDbPath(options.activeDatabasePath) {
    setModal(true);
    setWindowTitle(tr("Settings"));
    setMinimumSize(kMinDialogWidthPx, kMinDialogHeightPx);
    setupUi(options);
    applyDarkStyle();
    updateSecurityStateUi();
}

SettingsDialog::~SettingsDialog() {
    clearPasswordInputs();
}

void SettingsDialog::setupUi(const Options& options) {
    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    auto* bodyLayout = new QHBoxLayout();
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(0);

    // Left vertical navigation rail (FR-03).
    m_navList = new QListWidget(this);
    m_navList->setObjectName(QStringLiteral("settingsNavList"));
    m_navList->setFixedWidth(kNavListWidthPx);
    m_navList->setFrameShape(QFrame::NoFrame);
    m_navList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_navList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_navList->setFocusPolicy(Qt::StrongFocus);
    m_navList->addItem(tr("Security"));
    m_navList->addItem(tr("Editor"));
    m_navList->addItem(tr("Spell Check"));
    m_navList->addItem(tr("Storage & Backups"));

    // Right stacked pages area.
    m_pagesStack = new QStackedWidget(this);
    m_pagesStack->setObjectName(QStringLiteral("settingsPagesStack"));
    m_pagesStack->addWidget(createSecurityPage());
    m_pagesStack->addWidget(createEditorPage(options.defaultPasteMode));
    m_pagesStack->addWidget(createSpellCheckPage(options));
    m_pagesStack->addWidget(createStoragePage(options));

    connect(m_navList, &QListWidget::currentRowChanged, m_pagesStack,
            &QStackedWidget::setCurrentIndex);

    m_navList->setCurrentRow(SecuritySection);

    bodyLayout->addWidget(m_navList);
    bodyLayout->addWidget(m_pagesStack, 1);
    rootLayout->addLayout(bodyLayout, 1);

    // Footer bar.
    auto* footerFrame = new QFrame(this);
    footerFrame->setObjectName(QStringLiteral("settingsFooterBar"));
    auto* footerLayout = new QHBoxLayout(footerFrame);
    footerLayout->setContentsMargins(16, 10, 16, 10);
    footerLayout->addStretch();
    auto* closeButton = new QPushButton(tr("Close"), footerFrame);
    closeButton->setObjectName(QStringLiteral("settingsCloseButton"));
    connect(closeButton, &QPushButton::clicked, this, &SettingsDialog::close);
    footerLayout->addWidget(closeButton);
    rootLayout->addWidget(footerFrame);
}

QWidget* SettingsDialog::createSecurityPage() {
    auto* page = new QWidget(m_pagesStack);
    page->setObjectName(QStringLiteral("settingsSecurityPage"));
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(20, 16, 20, 16);
    layout->setSpacing(10);

    layout->addWidget(makeSectionHeader(tr("Security"), page));

    m_vaultStatusLabel = new QLabel(page);
    m_vaultStatusLabel->setWordWrap(true);
    m_vaultStatusLabel->setObjectName(QStringLiteral("settingsVaultStatusLabel"));
    layout->addWidget(m_vaultStatusLabel);

    m_passwordModeLabel = new QLabel(page);
    m_passwordModeLabel->setObjectName(QStringLiteral("settingsPasswordModeLabel"));
    layout->addWidget(m_passwordModeLabel);

    auto* passwordForm = new QFormLayout();
    passwordForm->setHorizontalSpacing(12);
    passwordForm->setVerticalSpacing(8);

    m_newPasswordEdit = new QLineEdit(page);
    m_newPasswordEdit->setObjectName(QStringLiteral("settingsNewPasswordEdit"));
    m_newPasswordEdit->setEchoMode(QLineEdit::Password);
    m_newPasswordEdit->setPlaceholderText(tr("%1–%2 characters")
                                              .arg(PasswordDialog::kMinPasswordLength)
                                              .arg(PasswordDialog::kMaxPasswordLength));
    passwordForm->addRow(tr("New password:"), m_newPasswordEdit);

    m_confirmPasswordEdit = new QLineEdit(page);
    m_confirmPasswordEdit->setObjectName(QStringLiteral("settingsConfirmPasswordEdit"));
    m_confirmPasswordEdit->setEchoMode(QLineEdit::Password);
    m_confirmPasswordEdit->setPlaceholderText(tr("Repeat new password"));
    passwordForm->addRow(tr("Confirm password:"), m_confirmPasswordEdit);

    layout->addLayout(passwordForm);

    m_securityStatusLabel = new QLabel(page);
    m_securityStatusLabel->setObjectName(QStringLiteral("settingsSecurityStatusLabel"));
    m_securityStatusLabel->setWordWrap(true);
    m_securityStatusLabel->hide();
    layout->addWidget(m_securityStatusLabel);

    auto* securityButtons = new QHBoxLayout();
    securityButtons->setSpacing(8);

    m_applyPasswordButton = new QPushButton(page);
    m_applyPasswordButton->setObjectName(QStringLiteral("settingsApplyPasswordButton"));
    connect(m_applyPasswordButton, &QPushButton::clicked, this,
            &SettingsDialog::handleApplyPasswordClicked);
    securityButtons->addWidget(m_applyPasswordButton);

    securityButtons->addStretch();

    m_lockSessionButton = new QPushButton(tr("Lock Session"), page);
    m_lockSessionButton->setObjectName(QStringLiteral("settingsLockSessionButton"));
    connect(m_lockSessionButton, &QPushButton::clicked, this, [this]() {
        clearPasswordInputs();
        emit lockSessionRequested();
    });
    securityButtons->addWidget(m_lockSessionButton);

    layout->addLayout(securityButtons);
    layout->addStretch();
    return page;
}

QWidget* SettingsDialog::createEditorPage(PasteMode initialMode) {
    auto* page = new QWidget(m_pagesStack);
    page->setObjectName(QStringLiteral("settingsEditorPage"));
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(20, 16, 20, 16);
    layout->setSpacing(10);

    layout->addWidget(makeSectionHeader(tr("Editor"), page));

    auto* editorForm = new QFormLayout();
    editorForm->setHorizontalSpacing(12);
    editorForm->setVerticalSpacing(8);

    m_pasteModeCombo = new QComboBox(page);
    m_pasteModeCombo->setObjectName(QStringLiteral("settingsPasteModeCombo"));
    m_pasteModeCombo->addItem(tr("Plain text (no formatting)"),
                              static_cast<int>(PasteMode::PlainText));
    m_pasteModeCombo->addItem(tr("Rich text (with images)"), static_cast<int>(PasteMode::RichText));
    m_pasteModeCombo->addItem(tr("Ask each time"), static_cast<int>(PasteMode::Prompt));
    connect(m_pasteModeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &SettingsDialog::handlePasteModeChanged);
    editorForm->addRow(tr("Default paste mode:"), m_pasteModeCombo);
    layout->addLayout(editorForm);

    m_pasteModeHintLabel = new QLabel(
        tr("Controls how external text and HTML are pasted with Ctrl+V.\n"
           "Rich paste is sanitized for the pure-black theme and imports offline data/local "
           "images only. External web URLs are never fetched."),
        page);
    m_pasteModeHintLabel->setObjectName(QStringLiteral("settingsPasteModeHintLabel"));
    m_pasteModeHintLabel->setWordWrap(true);
    layout->addWidget(m_pasteModeHintLabel);

    setPasteMode(initialMode);

    layout->addStretch();
    return page;
}

QWidget* SettingsDialog::createSpellCheckPage(const Options& options) {
    auto* page = new QWidget(m_pagesStack);
    page->setObjectName(QStringLiteral("settingsSpellCheckPage"));
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(20, 16, 20, 16);
    layout->setSpacing(10);

    layout->addWidget(makeSectionHeader(tr("Spell Check"), page));

    auto* spellForm = new QFormLayout();
    spellForm->setHorizontalSpacing(12);
    spellForm->setVerticalSpacing(8);

    m_spellLanguageCombo = new QComboBox(page);
    m_spellLanguageCombo->setObjectName(QStringLiteral("settingsSpellLanguageCombo"));
    connect(m_spellLanguageCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &SettingsDialog::handleSpellLanguageChanged);
    spellForm->addRow(tr("Language:"), m_spellLanguageCombo);
    layout->addLayout(spellForm);

#if defined(Q_OS_WIN)
    m_spellInstallHintLabel =
        new QLabel(tr("To install additional offline dictionaries on Windows, copy matching "
                      "Hunspell .aff and .dic files into:\n"
                      "<application folder>\\dictionaries or "
                      "%LOCALAPPDATA%\\simple-text-editor\\dictionaries"),
                   page);
#else
    m_spellInstallHintLabel =
        new QLabel(tr("To install additional offline dictionaries on Arch Linux:\n"
                      "sudo pacman -S hunspell-en_us hunspell-pt_br"),
                   page);
#endif
    m_spellInstallHintLabel->setObjectName(QStringLiteral("settingsSpellInstallHintLabel"));
    m_spellInstallHintLabel->setWordWrap(true);
    layout->addWidget(m_spellInstallHintLabel);

    populateDictionaries(options.extraDictionaryDirs, options.currentSpellLocale);

    layout->addStretch();
    return page;
}

QWidget* SettingsDialog::createStoragePage(const Options& options) {
    auto* page = new QWidget(m_pagesStack);
    page->setObjectName(QStringLiteral("settingsStoragePage"));
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(20, 16, 20, 16);
    layout->setSpacing(10);

    layout->addWidget(makeSectionHeader(tr("Storage & Backups"), page));

    auto* storageForm = new QFormLayout();
    storageForm->setHorizontalSpacing(12);
    storageForm->setVerticalSpacing(8);

    m_trashRetentionSpinBox = new QSpinBox(page);
    m_trashRetentionSpinBox->setObjectName(QStringLiteral("settingsTrashRetentionSpinBox"));
    m_trashRetentionSpinBox->setRange(0, 3650);
    m_trashRetentionSpinBox->setSpecialValueText(tr("0 days (Infinite)"));
    m_trashRetentionSpinBox->setSuffix(tr(" days"));
    m_trashRetentionSpinBox->setValue(std::clamp(options.trashRetentionDays, 0, 3650));
    connect(m_trashRetentionSpinBox, &QSpinBox::valueChanged, this,
            &SettingsDialog::trashRetentionDaysChanged);
    storageForm->addRow(tr("Trash retention:"), m_trashRetentionSpinBox);

    m_maxBackupsSpinBox = new QSpinBox(page);
    m_maxBackupsSpinBox->setObjectName(QStringLiteral("settingsMaxBackupsSpinBox"));
    m_maxBackupsSpinBox->setRange(0, 2);
    m_maxBackupsSpinBox->setSpecialValueText(tr("0 (Disabled)"));
    m_maxBackupsSpinBox->setValue(std::clamp(options.maxBackups, 0, 2));
    connect(m_maxBackupsSpinBox, &QSpinBox::valueChanged, this, &SettingsDialog::maxBackupsChanged);
    storageForm->addRow(tr("Backups on close:"), m_maxBackupsSpinBox);

    layout->addLayout(storageForm);
    layout->addStretch();
    return page;
}

void SettingsDialog::applyDarkStyle() {
    setStyleSheet(
        QStringLiteral("QDialog { background-color: #000000; color: #FFFFFF; }"
                       "QListWidget#settingsNavList {"
                       "  background-color: #0A0A0A;"
                       "  color: #D0D0D0;"
                       "  border: none;"
                       "  border-right: 1px solid #222222;"
                       "  outline: 0;"
                       "  padding: 8px 0px;"
                       "}"
                       "QListWidget#settingsNavList::item {"
                       "  padding: 10px 16px;"
                       "  border-left: 2px solid transparent;"
                       "}"
                       "QListWidget#settingsNavList::item:hover {"
                       "  background-color: #1A1A1A;"
                       "  color: #FFFFFF;"
                       "}"
                       "QListWidget#settingsNavList::item:selected {"
                       "  background-color: #242424;"
                       "  color: #FFFFFF;"
                       "  border-left: 2px solid #FFFFFF;"
                       "  font-weight: bold;"
                       "}"
                       "QStackedWidget#settingsPagesStack { background-color: #000000; }"
                       "QFrame#settingsFooterBar {"
                       "  background-color: #0A0A0A;"
                       "  border-top: 1px solid #222222;"
                       "}"
                       "QFrame#settingsSectionDivider {"
                       "  background-color: #222222;"
                       "  max-height: 1px;"
                       "  border: none;"
                       "}"
                       "QLabel#settingsSectionHeading {"
                       "  color: #FFFFFF;"
                       "  font-size: 14px;"
                       "  font-weight: bold;"
                       "}"
                       "QLabel { color: #E0E0E0; font-weight: normal; }"
                       "QLabel#settingsPasswordModeLabel { color: #FFFFFF; font-weight: bold; }"
                       "QLabel#settingsSpellInstallHintLabel,"
                       "QLabel#settingsPasteModeHintLabel { color: #9E9E9E; font-size: 11px; }"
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

void SettingsDialog::selectSection(Section section) {
    if (m_navList != nullptr) {
        m_navList->setCurrentRow(static_cast<int>(section));
    }
}

void SettingsDialog::setDatabaseState(bool hasOpenDatabase, bool isEncrypted,
                                      const QString& activeDatabasePath) {
    m_hasOpenDatabase = hasOpenDatabase;
    m_isEncrypted = hasOpenDatabase && isEncrypted;
    m_activeDbPath = hasOpenDatabase ? activeDatabasePath : QString{};
    updateSecurityStateUi();
}

void SettingsDialog::setPasteMode(PasteMode mode) {
    if (m_pasteModeCombo == nullptr) {
        return;
    }
    const int idx = m_pasteModeCombo->findData(static_cast<int>(mode));
    if (idx < 0) {
        return;
    }
    m_updatingPasteMode = true;
    m_pasteModeCombo->setCurrentIndex(idx);
    m_updatingPasteMode = false;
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

void SettingsDialog::handlePasteModeChanged(int index) {
    if (m_updatingPasteMode || m_pasteModeCombo == nullptr || index < 0) {
        return;
    }
    const int raw = m_pasteModeCombo->itemData(index).toInt();
    emit pasteModeChanged(static_cast<PasteMode>(raw));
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

PasteMode SettingsDialog::selectedPasteMode() const {
    if (m_pasteModeCombo == nullptr) {
        return PasteMode::PlainText;
    }
    return static_cast<PasteMode>(m_pasteModeCombo->currentData().toInt());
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

QListWidget* SettingsDialog::navListWidget() const noexcept {
    return m_navList;
}

QStackedWidget* SettingsDialog::pagesStack() const noexcept {
    return m_pagesStack;
}

QPushButton* SettingsDialog::applyPasswordButton() const noexcept {
    return m_applyPasswordButton;
}

QPushButton* SettingsDialog::lockSessionButton() const noexcept {
    return m_lockSessionButton;
}

QComboBox* SettingsDialog::pasteModeComboBox() const noexcept {
    return m_pasteModeCombo;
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
