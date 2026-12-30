#include "services/SpellChecker.h"

#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTextDocument>

#include <hunspell.hxx>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace ste {

namespace {

const QColor kMisspelledUnderlineColor(0xE0, 0x52, 0x52);

bool isApostrophe(QChar ch) noexcept {
    return ch == QLatin1Char('\'') || ch == QChar(0x2019);
}

bool isUrlOrEmailToken(QStringView token) noexcept {
    if (token.contains(QStringLiteral("://")) || token.contains(QLatin1Char('@'))) {
        return true;
    }
    return token.startsWith(QStringLiteral("www."), Qt::CaseInsensitive);
}

bool isUtf8EncodingName(const char* encoding) noexcept {
    if (encoding == nullptr) {
        return true;
    }
    const QString name = QString::fromLatin1(encoding).trimmed().toUpper();
    return name.isEmpty() || name == QStringLiteral("UTF-8") || name == QStringLiteral("UTF8");
}

} // namespace

SpellChecker::SpellChecker(QTextDocument* parent) : QSyntaxHighlighter(parent) {
    m_misspelledFormat.setUnderlineStyle(QTextCharFormat::SpellCheckUnderline);
    m_misspelledFormat.setUnderlineColor(kMisspelledUnderlineColor);
}

SpellChecker::~SpellChecker() = default;

bool SpellChecker::loadDictionary(const QString& affPath, const QString& dicPath) {
    const QFileInfo affInfo(affPath);
    const QFileInfo dicInfo(dicPath);
    if (!affInfo.exists() || !affInfo.isFile() || !affInfo.isReadable() || !dicInfo.exists() ||
        !dicInfo.isFile() || !dicInfo.isReadable()) {
        return false;
    }

    const QByteArray affBytes = affInfo.absoluteFilePath().toUtf8();
    const QByteArray dicBytes = dicInfo.absoluteFilePath().toUtf8();
    auto hunspell = std::make_unique<Hunspell>(affBytes.constData(), dicBytes.constData());
    if (!hunspell) {
        return false;
    }

    m_hunspell = std::move(hunspell);
    m_affPath = affInfo.absoluteFilePath();
    m_dicPath = dicInfo.absoluteFilePath();
    m_isUtf8Dictionary = isUtf8EncodingName(m_hunspell->get_dic_encoding());

    for (const QString& word : std::as_const(m_sessionWords)) {
        m_hunspell->add(encodeWord(word));
    }

    if (m_enabled && document() != nullptr) {
        rehighlight();
    }
    return true;
}

bool SpellChecker::loadDefaultDictionary(const QStringList& extraSearchDirs) {
    const std::vector<DictionaryInfo> dicts = discoverSystemDictionaries(extraSearchDirs);
    if (dicts.empty()) {
        return false;
    }

    auto findByLocale = [&dicts](const QString& target) -> const DictionaryInfo* {
        for (const DictionaryInfo& info : dicts) {
            if (info.locale.compare(target, Qt::CaseInsensitive) == 0) {
                return &info;
            }
        }
        return nullptr;
    };

    const QString systemLocale = QLocale::system().name();
    const DictionaryInfo* selected = findByLocale(systemLocale);
    if (selected == nullptr) {
        selected = findByLocale(QStringLiteral("en_US"));
    }
    if (selected == nullptr) {
        selected = findByLocale(QStringLiteral("en_GB"));
    }
    if (selected == nullptr) {
        for (const DictionaryInfo& info : dicts) {
            if (info.locale.startsWith(QStringLiteral("en"), Qt::CaseInsensitive)) {
                selected = &info;
                break;
            }
        }
    }
    if (selected == nullptr) {
        selected = &dicts.front();
    }

    return loadDictionary(selected->affPath, selected->dicPath);
}

bool SpellChecker::isDictionaryLoaded() const noexcept {
    return m_hunspell != nullptr;
}

void SpellChecker::setEnabled(bool enabled) {
    if (m_enabled == enabled) {
        return;
    }
    m_enabled = enabled;
    if (document() != nullptr) {
        rehighlight();
    }
}

bool SpellChecker::isEnabled() const noexcept {
    return m_enabled;
}

bool SpellChecker::isWordMisspelled(const QString& word) const {
    if (!m_hunspell) {
        return false;
    }
    const QString trimmed = word.trimmed();
    if (trimmed.isEmpty()) {
        return false;
    }
    if (m_sessionWords.contains(trimmed) || m_sessionWords.contains(trimmed.toLower())) {
        return false;
    }
    return !m_hunspell->spell(encodeWord(trimmed));
}

QStringList SpellChecker::suggestions(const QString& word) const {
    QStringList result;
    if (!m_hunspell) {
        return result;
    }
    const QString trimmed = word.trimmed();
    if (trimmed.isEmpty()) {
        return result;
    }

    const std::vector<std::string> rawSuggestions = m_hunspell->suggest(encodeWord(trimmed));
    result.reserve(static_cast<qsizetype>(rawSuggestions.size()));
    for (const std::string& candidate : rawSuggestions) {
        const QString decoded = decodeWord(candidate);
        if (!decoded.isEmpty() && !result.contains(decoded)) {
            result.append(decoded);
        }
    }
    return result;
}

void SpellChecker::addWord(const QString& word) {
    const QString trimmed = word.trimmed();
    if (trimmed.isEmpty()) {
        return;
    }
    m_sessionWords.insert(trimmed);
    if (m_hunspell) {
        m_hunspell->add(encodeWord(trimmed));
    }
    if (m_enabled && document() != nullptr) {
        rehighlight();
    }
}

std::vector<DictionaryInfo>
SpellChecker::discoverSystemDictionaries(const QStringList& extraSearchDirs) {
    QStringList searchDirs = extraSearchDirs;
    if (QCoreApplication::instance() != nullptr) {
        const QString appDir = QCoreApplication::applicationDirPath();
        if (!appDir.isEmpty()) {
            searchDirs.append(QDir(appDir).filePath(QStringLiteral("dictionaries")));
        }
    }
    searchDirs.append(QStringLiteral("/usr/share/hunspell"));
    searchDirs.append(QStringLiteral("/usr/share/myspell/dicts"));
    searchDirs.append(QStringLiteral("/usr/share/myspell"));

    std::vector<DictionaryInfo> results;
    QSet<QString> seenLocales;

    for (const QString& dirPath : std::as_const(searchDirs)) {
        if (dirPath.isEmpty()) {
            continue;
        }
        const QDir dir(dirPath);
        if (!dir.exists()) {
            continue;
        }
        const QFileInfoList dicFiles = dir.entryInfoList(QStringList{QStringLiteral("*.dic")},
                                                         QDir::Files | QDir::Readable, QDir::Name);
        for (const QFileInfo& dicInfo : dicFiles) {
            const QString locale = dicInfo.completeBaseName();
            if (locale.isEmpty() || seenLocales.contains(locale)) {
                continue;
            }
            const QFileInfo affInfo(dir.filePath(locale + QStringLiteral(".aff")));
            if (!affInfo.exists() || !affInfo.isFile() || !affInfo.isReadable()) {
                continue;
            }
            seenLocales.insert(locale);
            results.push_back(DictionaryInfo{
                .locale = locale,
                .affPath = affInfo.absoluteFilePath(),
                .dicPath = dicInfo.absoluteFilePath(),
            });
        }
    }

    return results;
}

void SpellChecker::highlightBlock(const QString& text) {
    if (!m_enabled || !m_hunspell || text.isEmpty()) {
        return;
    }

    const qsizetype len = text.size();
    qsizetype pos = 0;

    while (pos < len) {
        while (pos < len && text.at(pos).isSpace()) {
            ++pos;
        }
        if (pos >= len) {
            break;
        }

        const qsizetype tokenStart = pos;
        while (pos < len && !text.at(pos).isSpace()) {
            ++pos;
        }
        const QStringView token = QStringView(text).sliced(tokenStart, pos - tokenStart);
        if (isUrlOrEmailToken(token)) {
            continue;
        }

        // Scan alphabetic words within this whitespace-delimited token, skipping words
        // attached to digits (e.g. "v0", "utf8", "123px").
        qsizetype i = tokenStart;
        while (i < pos) {
            if (!text.at(i).isLetter() && !text.at(i).isDigit()) {
                ++i;
                continue;
            }

            const qsizetype wordStart = i;
            bool hasDigit = false;
            while (i < pos) {
                const QChar ch = text.at(i);
                if (ch.isLetter()) {
                    ++i;
                } else if (ch.isDigit()) {
                    hasDigit = true;
                    ++i;
                } else if (isApostrophe(ch) && i > wordStart && (i + 1) < pos &&
                           text.at(i + 1).isLetter()) {
                    ++i;
                } else {
                    break;
                }
            }

            const qsizetype wordLen = i - wordStart;
            if (!hasDigit && wordLen >= 2) {
                const QString word = text.mid(wordStart, wordLen);
                if (isWordMisspelled(word)) {
                    setFormat(static_cast<int>(wordStart), static_cast<int>(wordLen),
                              m_misspelledFormat);
                }
            }
        }
    }
}

std::string SpellChecker::encodeWord(const QString& word) const {
    const QByteArray encoded = m_isUtf8Dictionary ? word.toUtf8() : word.toLatin1();
    return std::string(encoded.constData(), static_cast<std::size_t>(encoded.size()));
}

QString SpellChecker::decodeWord(const std::string& word) const {
    const auto size = static_cast<qsizetype>(word.size());
    return m_isUtf8Dictionary ? QString::fromUtf8(word.data(), size)
                              : QString::fromLatin1(word.data(), size);
}

} // namespace ste
