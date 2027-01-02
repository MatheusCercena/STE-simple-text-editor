#include "app/AppConfig.h"

#include "app/AppPaths.h"

#include <QMetaType>
#include <QVariant>

#include <algorithm>

namespace ste {
namespace {

const QString kKeyLastVaultPath = QStringLiteral("vault/lastDatabasePath");
const QString kKeySpellLanguage = QStringLiteral("spell/language");
const QString kKeySpellEnabled = QStringLiteral("spell/enabled");
const QString kKeyPasteRichPrompt = QStringLiteral("editor/pasteRichPrompt");
const QString kKeyDefaultPasteMode = QStringLiteral("editor/defaultPasteMode");
const QString kKeyPasteNoticeShown = QStringLiteral("editor/pasteNoticeShown");
const QString kKeyMaxBackups = QStringLiteral("storage/maxBackups");
const QString kKeyTrashRetentionDays = QStringLiteral("storage/trashRetentionDays");
const QString kKeyToolbarPinned = QStringLiteral("ui/toolbarPinned");

} // namespace

AppConfig::AppConfig(const AppPaths& paths) : AppConfig(paths.configFilePath()) {
}

AppConfig::AppConfig(const QString& iniFilePath) : m_settings(iniFilePath, QSettings::IniFormat) {
}

QString AppConfig::filePath() const {
    return m_settings.fileName();
}

QSettings::Status AppConfig::status() const noexcept {
    return m_settings.status();
}

bool AppConfig::isWritable() const {
    return m_settings.isWritable();
}

QString AppConfig::lastVaultPath() const {
    return m_settings.value(kKeyLastVaultPath).toString().trimmed();
}

void AppConfig::setLastVaultPath(const QString& path) {
    writeTrimmedStringOrRemove(kKeyLastVaultPath, path);
}

QString AppConfig::spellCheckLanguage() const {
    return m_settings.value(kKeySpellLanguage).toString().trimmed();
}

void AppConfig::setSpellCheckLanguage(const QString& locale) {
    writeTrimmedStringOrRemove(kKeySpellLanguage, locale);
}

bool AppConfig::spellCheckEnabled() const {
    return readBool(kKeySpellEnabled, kDefaultSpellCheckEnabled);
}

void AppConfig::setSpellCheckEnabled(bool enabled) {
    m_settings.setValue(kKeySpellEnabled, enabled);
}

bool AppConfig::pasteRichPrompt() const {
    return readBool(kKeyPasteRichPrompt, kDefaultPasteRichPrompt);
}

void AppConfig::setPasteRichPrompt(bool enabled) {
    m_settings.setValue(kKeyPasteRichPrompt, enabled);
}

PasteMode AppConfig::defaultPasteMode() const {
    if (!m_settings.contains(kKeyDefaultPasteMode)) {
        return pasteRichPrompt() ? PasteMode::Prompt : kDefaultPasteMode;
    }

    const QString value = m_settings.value(kKeyDefaultPasteMode).toString().trimmed().toLower();
    if (value == QLatin1StringView("rich")) {
        return PasteMode::RichText;
    }
    if (value == QLatin1StringView("prompt")) {
        return PasteMode::Prompt;
    }
    if (value == QLatin1StringView("plain")) {
        return PasteMode::PlainText;
    }
    return kDefaultPasteMode;
}

void AppConfig::setDefaultPasteMode(PasteMode mode) {
    switch (mode) {
    case PasteMode::RichText:
        m_settings.setValue(kKeyDefaultPasteMode, QStringLiteral("rich"));
        m_settings.setValue(kKeyPasteRichPrompt, false);
        break;
    case PasteMode::Prompt:
        m_settings.setValue(kKeyDefaultPasteMode, QStringLiteral("prompt"));
        m_settings.setValue(kKeyPasteRichPrompt, true);
        break;
    case PasteMode::PlainText:
    default:
        m_settings.setValue(kKeyDefaultPasteMode, QStringLiteral("plain"));
        m_settings.setValue(kKeyPasteRichPrompt, false);
        break;
    }
}

bool AppConfig::pasteNoticeShown() const {
    return readBool(kKeyPasteNoticeShown, kDefaultPasteNoticeShown);
}

void AppConfig::setPasteNoticeShown(bool shown) {
    m_settings.setValue(kKeyPasteNoticeShown, shown);
}

int AppConfig::maxBackups() const {
    return readClampedInt(kKeyMaxBackups, kDefaultMaxBackups, kMaxBackupsMin, kMaxBackupsMax);
}

void AppConfig::setMaxBackups(int count) {
    m_settings.setValue(kKeyMaxBackups, std::clamp(count, kMaxBackupsMin, kMaxBackupsMax));
}

int AppConfig::trashRetentionDays() const {
    return readClampedInt(kKeyTrashRetentionDays, kDefaultTrashRetentionDays,
                          kTrashRetentionDaysMin, kTrashRetentionDaysMax);
}

void AppConfig::setTrashRetentionDays(int days) {
    m_settings.setValue(kKeyTrashRetentionDays,
                        std::clamp(days, kTrashRetentionDaysMin, kTrashRetentionDaysMax));
}

bool AppConfig::toolbarPinned() const {
    return readBool(kKeyToolbarPinned, kDefaultToolbarPinned);
}

void AppConfig::setToolbarPinned(bool pinned) {
    m_settings.setValue(kKeyToolbarPinned, pinned);
}

bool AppConfig::sync() {
    m_settings.sync();
    return m_settings.status() == QSettings::NoError;
}

int AppConfig::readClampedInt(const QString& key, int defaultValue, int minValue,
                              int maxValue) const {
    if (!m_settings.contains(key)) {
        return defaultValue;
    }

    const QVariant raw = m_settings.value(key);
    if (raw.typeId() == QMetaType::QString && raw.toString().trimmed().isEmpty()) {
        return defaultValue;
    }

    bool ok = false;
    const int parsed = raw.toInt(&ok);
    if (!ok) {
        return defaultValue;
    }
    return std::clamp(parsed, minValue, maxValue);
}

bool AppConfig::readBool(const QString& key, bool defaultValue) const {
    if (!m_settings.contains(key)) {
        return defaultValue;
    }

    const QVariant raw = m_settings.value(key);
    if (raw.typeId() == QMetaType::Bool) {
        return raw.toBool();
    }
    if (raw.typeId() == QMetaType::Int || raw.typeId() == QMetaType::LongLong ||
        raw.typeId() == QMetaType::UInt || raw.typeId() == QMetaType::ULongLong) {
        const long long num = raw.toLongLong();
        if (num == 0) {
            return false;
        }
        if (num == 1) {
            return true;
        }
        return defaultValue;
    }

    const QString text = raw.toString().trimmed().toLower();
    if (text == QStringLiteral("true") || text == QStringLiteral("1") ||
        text == QStringLiteral("yes") || text == QStringLiteral("on")) {
        return true;
    }
    if (text == QStringLiteral("false") || text == QStringLiteral("0") ||
        text == QStringLiteral("no") || text == QStringLiteral("off")) {
        return false;
    }
    return defaultValue;
}

void AppConfig::writeTrimmedStringOrRemove(const QString& key, const QString& value) {
    const QString trimmed = value.trimmed();
    if (trimmed.isEmpty()) {
        m_settings.remove(key);
        return;
    }
    m_settings.setValue(key, trimmed);
}

} // namespace ste
