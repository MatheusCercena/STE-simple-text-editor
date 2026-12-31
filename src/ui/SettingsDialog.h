#pragma once

#include "services/SpellChecker.h"
#include "utils/Types.h"

#include <QDialog>
#include <QString>
#include <QStringList>

#include <memory>
#include <vector>

class QCloseEvent;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QStackedWidget;

namespace ste {

class SecureBuffer;

// Flat pure-black dark modal settings dialog with a vertical left navigation rail (FR-03):
// Security (Encrypt Vault / Change Password + Lock Session), Editor (Default paste mode, FR-15),
// Spell Check language, and Storage & Backups (Trash retention + automatic backup rotation).
class SettingsDialog : public QDialog {
    Q_OBJECT

public:
    enum Section {
        SecuritySection = 0,
        EditorSection = 1,
        SpellCheckSection = 2,
        StorageSection = 3,
    };

    struct Options {
        bool hasOpenDatabase = false;
        bool isEncrypted = false;
        QString activeDatabasePath;
        PasteMode defaultPasteMode = PasteMode::PlainText;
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
    void setPasteMode(PasteMode mode);
    void refreshDictionaries(const QStringList& extraDictionaryDirs = {},
                             const QString& preferredLocale = QString{});
    void selectSection(Section section);

    bool isDatabaseOpen() const noexcept;
    bool isDatabaseEncrypted() const noexcept;
    PasteMode selectedPasteMode() const;
    QString selectedSpellLocale() const;
    int trashRetentionDays() const;
    int maxBackups() const;
    QString securityActionTitle() const;

    QListWidget* navListWidget() const noexcept;
    QStackedWidget* pagesStack() const noexcept;
    QPushButton* applyPasswordButton() const noexcept;
    QPushButton* lockSessionButton() const noexcept;
    QComboBox* pasteModeComboBox() const noexcept;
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
    void pasteModeChanged(ste::PasteMode mode);
    void spellLanguageSelected(const QString& locale, const QString& affPath,
                               const QString& dicPath);
    void trashRetentionDaysChanged(int days);
    void maxBackupsChanged(int count);

protected:
    void closeEvent(QCloseEvent* event) override;

private slots:
    void handleApplyPasswordClicked();
    void handlePasteModeChanged(int index);
    void handleSpellLanguageChanged(int index);

private:
    void setupUi(const Options& options);
    QWidget* createSecurityPage();
    QWidget* createEditorPage(PasteMode initialMode);
    QWidget* createSpellCheckPage(const Options& options);
    QWidget* createStoragePage(const Options& options);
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
    bool m_updatingPasteMode = false;

    QListWidget* m_navList = nullptr;
    QStackedWidget* m_pagesStack = nullptr;

    QLabel* m_vaultStatusLabel = nullptr;
    QLabel* m_passwordModeLabel = nullptr;
    QLineEdit* m_newPasswordEdit = nullptr;
    QLineEdit* m_confirmPasswordEdit = nullptr;
    QLabel* m_securityStatusLabel = nullptr;
    QPushButton* m_applyPasswordButton = nullptr;
    QPushButton* m_lockSessionButton = nullptr;

    QComboBox* m_pasteModeCombo = nullptr;
    QLabel* m_pasteModeHintLabel = nullptr;

    QComboBox* m_spellLanguageCombo = nullptr;
    QLabel* m_spellInstallHintLabel = nullptr;

    QSpinBox* m_trashRetentionSpinBox = nullptr;
    QSpinBox* m_maxBackupsSpinBox = nullptr;
};

} // namespace ste
