#pragma once

#include "utils/Types.h"

#include <QSettings>
#include <QString>

namespace ste {

class AppPaths;

// File-backed INI configuration wrapper using QSettings::IniFormat.
// Key names for existing persisted preferences match MainWindow_Session.cpp exactly.
class AppConfig {
public:
    static constexpr int kDefaultMaxBackups = 2;
    static constexpr int kMaxBackupsMin = 0;
    static constexpr int kMaxBackupsMax = 2;

    static constexpr int kDefaultTrashRetentionDays = 30;
    static constexpr int kTrashRetentionDaysMin = 0;
    static constexpr int kTrashRetentionDaysMax = 3650;

    static constexpr bool kDefaultSpellCheckEnabled = false;
    static constexpr bool kDefaultPasteRichPrompt = false;
    static constexpr PasteMode kDefaultPasteMode = PasteMode::PlainText;
    static constexpr bool kDefaultPasteNoticeShown = false;
    static constexpr bool kDefaultToolbarPinned = true;

    explicit AppConfig(const AppPaths& paths);
    explicit AppConfig(const QString& iniFilePath);

    AppConfig(const AppConfig&) = delete;
    AppConfig& operator=(const AppConfig&) = delete;

    QString filePath() const;
    QSettings::Status status() const noexcept;
    bool isWritable() const;

    // vault/lastDatabasePath
    QString lastVaultPath() const;
    void setLastVaultPath(const QString& path);

    // spell/language
    QString spellCheckLanguage() const;
    void setSpellCheckLanguage(const QString& locale);

    // spell/enabled
    bool spellCheckEnabled() const;
    void setSpellCheckEnabled(bool enabled);

    // editor/pasteRichPrompt (legacy boolean kept for compatibility)
    bool pasteRichPrompt() const;
    void setPasteRichPrompt(bool enabled);

    // editor/defaultPasteMode ("plain", "rich", "prompt")
    PasteMode defaultPasteMode() const;
    void setDefaultPasteMode(PasteMode mode);

    // editor/pasteNoticeShown (one-time first external rich paste notice)
    bool pasteNoticeShown() const;
    void setPasteNoticeShown(bool shown);

    // storage/maxBackups (clamped to [0, 2])
    int maxBackups() const;
    void setMaxBackups(int count);

    // storage/trashRetentionDays (clamped to [0, 3650])
    int trashRetentionDays() const;
    void setTrashRetentionDays(int days);

    // ui/toolbarPinned
    bool toolbarPinned() const;
    void setToolbarPinned(bool pinned);

    // Flushes pending changes to disk. Returns true when QSettings reports NoError.
    bool sync();

private:
    int readClampedInt(const QString& key, int defaultValue, int minValue, int maxValue) const;
    bool readBool(const QString& key, bool defaultValue) const;
    void writeTrimmedStringOrRemove(const QString& key, const QString& value);

    QSettings m_settings;
};

} // namespace ste
