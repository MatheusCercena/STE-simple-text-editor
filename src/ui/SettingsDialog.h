#pragma once

#include "services/SpellChecker.h"

#include <QDialog>
#include <QString>
#include <QStringList>

#include <memory>
#include <vector>

class QCloseEvent;
class QComboBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;

namespace ste {

class SecureBuffer;

// Flat pure-black dark modal settings dialog designed for <= 4 clicks (FR-03):
// Security (Encrypt Vault / Change Password + Lock Session), Spell Check language,
// and Storage (Trash retention + automatic backup rotation).
class SettingsDialog : public QDialog {
    Q_OBJECT

public:
    struct Options {
        bool hasOpenDatabase = false;
        bool isEncrypted = false;
        QString activeDatabasePath;
        QString currentSpellLocale;
        int trashRetentionDays = 30;
        int maxBackups = 2;
        QStringList extraDictionaryDirs;
    };

    explicit SettingsDialog(const Options& options, QWidget* parent = nullptr);
    ~SettingsDialog() override;

    void setDatabaseState(bool hasOpenDatabase, bool isEncrypted,
                          const QString& activeDatabasePath = QString{});
    void setSecurityStatus(const QString& message, bool isError);
    void refreshDictionaries(const QStringList& extraDictionaryDirs = {},
                             const QString& preferredLocale = QString{});

    bool isDatabaseOpen() const noexcept;
    bool isDatabaseEncrypted() const noexcept;
    QString selectedSpellLocale() const;
    int trashRetentionDays() const;
    int maxBackups() const;
    QString securityActionTitle() const;

    QPushButton* applyPasswordButton() const noexcept;
    QPushButton* lockSessionButton() const noexcept;
    QComboBox* spellLanguageComboBox() const noexcept;
    QLabel* spellInstallHintLabel() const noexcept;
    QSpinBox* trashRetentionSpinBox() const noexcept;
    QSpinBox* maxBackupsSpinBox() const noexcept;
    QLineEdit* newPasswordEdit() const noexcept;
    QLineEdit* confirmPasswordEdit() const noexcept;
    QLabel* securityStatusLabel() const noexcept;

signals:
    void passwordChangeRequested(std::shared_ptr<ste::SecureBuffer> newPassphrase);
    void lockSessionRequested();
    void spellLanguageSelected(const QString& locale, const QString& affPath,
                               const QString& dicPath);
    void trashRetentionDaysChanged(int days);
    void maxBackupsChanged(int count);

protected:
    void closeEvent(QCloseEvent* event) override;

private slots:
    void handleApplyPasswordClicked();
    void handleSpellLanguageChanged(int index);

private:
    void setupUi(const Options& options);
    void applyDarkStyle();
    void populateDictionaries(const QStringList& extraDictionaryDirs,
                              const QString& preferredLocale);
    void updateSecurityStateUi();
    void clearPasswordInputs();

    bool m_hasOpenDatabase = false;
    bool m_isEncrypted = false;
    QString m_activeDbPath;
    std::vector<DictionaryInfo> m_dictionaries;
    bool m_populatingDictionaries = false;

    QGroupBox* m_securityGroup = nullptr;
    QLabel* m_vaultStatusLabel = nullptr;
    QLabel* m_passwordModeLabel = nullptr;
    QLineEdit* m_newPasswordEdit = nullptr;
    QLineEdit* m_confirmPasswordEdit = nullptr;
    QLabel* m_securityStatusLabel = nullptr;
    QPushButton* m_applyPasswordButton = nullptr;
    QPushButton* m_lockSessionButton = nullptr;

    QComboBox* m_spellLanguageCombo = nullptr;
    QLabel* m_spellInstallHintLabel = nullptr;

    QSpinBox* m_trashRetentionSpinBox = nullptr;
    QSpinBox* m_maxBackupsSpinBox = nullptr;
};

} // namespace ste
