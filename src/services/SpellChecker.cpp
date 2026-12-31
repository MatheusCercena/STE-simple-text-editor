#include "services/SpellChecker.h"

#include "services/HunspellHeader.h"
#include "utils/MemoryTuning.h"

#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QSet>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QTextBlock>
#include <QTextDocument>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace ste {

namespace {

const QColor kMisspelledUnderlineColor(0xFF, 0x2A, 0x2A);

bool isReadableRegularFile(const QString& path) {
    if (path.isEmpty()) {
        return false;
    }
    const QFileInfo info(path);
    return info.exists() && info.isFile() && info.isReadable();
}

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

// Encodes an absolute dictionary path for Hunspell's constructor. On Windows, Hunspell's internal
// FileMgr recognizes UTF-8 paths prefixed with "\\\\?\\" (converting them via MultiByteToWideChar).
QByteArray encodeHunspellPath(const QString& absPath) {
#if defined(Q_OS_WIN)
    QString native = QDir::toNativeSeparators(absPath);
    if (!native.startsWith(QStringLiteral("\\\\?\\"))) {
        if (native.startsWith(QStringLiteral("\\\\"))) {
            native = QStringLiteral("\\\\?\\UNC\\") + native.mid(2);
        } else {
            native = QStringLiteral("\\\\?\\") + native;
        }
    }
    return native.toUtf8();
#else
    return absPath.toUtf8();
#endif
}

} // namespace

SpellChecker::SpellChecker(QTextDocument* parent)
    : QSyntaxHighlighter(static_cast<QObject*>(parent)), m_targetDocument(parent) {
    m_misspelledFormat.setUnderlineStyle(QTextCharFormat::SpellCheckUnderline);
    m_misspelledFormat.setUnderlineColor(kMisspelledUnderlineColor);

    m_loadPool.setMaxThreadCount(1);
    m_loadPool.setExpiryTimeout(5'000);
    if constexpr (!isAddressSanitizerBuild()) {
        // 2 MiB stack gives Hunspell comfortable recursion/buffer headroom while avoiding 8 MiB
        // default virtual stacks and QThreadPool::globalInstance() thread proliferation.
        m_loadPool.setStackSize(2U * 1024U * 1024U);
    }

    m_loadWatcher = new QFutureWatcher<AsyncLoadResult>(this);
    connect(m_loadWatcher, &QFutureWatcher<AsyncLoadResult>::finished, this,
            &SpellChecker::onAsyncLoadFinished);

    m_idleUnloadTimer = new QTimer(this);
    m_idleUnloadTimer->setSingleShot(true);
    m_idleUnloadTimer->setInterval(kDefaultIdleUnloadMs);
    connect(m_idleUnloadTimer, &QTimer::timeout, this, [this]() {
        if (m_enabled && m_hunspell) {
            // Preserve bounded word cache (~100 KB) so subsequent edits on cached words
            // do not trigger unnecessary background dictionary reloads.
            unloadDictionary(false);
        }
    });
}

SpellChecker::~SpellChecker() {
    ++m_loadGeneration;
    if (m_loadWatcher != nullptr) {
        m_loadWatcher->disconnect(this);
        if (m_loadWatcher->isRunning()) {
            m_loadWatcher->waitForFinished();
        }
    }
    m_loadPool.waitForDone();
}

void SpellChecker::setTargetDocument(QTextDocument* doc) {
    m_targetDocument = doc;
    m_pendingBlocks.clear();
    if (m_enabled) {
        if (document() != m_targetDocument) {
            setDocument(m_targetDocument);
        }
    } else if (document() != nullptr) {
        setDocument(nullptr);
    }
}

QTextDocument* SpellChecker::targetDocument() const noexcept {
    return m_targetDocument;
}

bool SpellChecker::loadHunspellHandle(const QString& affPath, const QString& dicPath) const {
    if (!isReadableRegularFile(affPath) || !isReadableRegularFile(dicPath)) {
        return false;
    }

    const QFileInfo affInfo(affPath);
    const QFileInfo dicInfo(dicPath);
    const QByteArray affBytes = encodeHunspellPath(affInfo.absoluteFilePath());
    const QByteArray dicBytes = encodeHunspellPath(dicInfo.absoluteFilePath());
    auto hunspell = std::make_unique<Hunspell>(affBytes.constData(), dicBytes.constData());
    if (!hunspell) {
        return false;
    }

    m_hunspell = std::move(hunspell);
    m_isUtf8Dictionary = isUtf8EncodingName(m_hunspell->get_dic_encoding());

    for (const QString& word : std::as_const(m_sessionWords)) {
        m_hunspell->add(encodeWord(word));
    }

    return true;
}

bool SpellChecker::loadDictionary(const QString& affPath, const QString& dicPath) {
    if (!isReadableRegularFile(affPath) || !isReadableRegularFile(dicPath)) {
        return false;
    }

    const QString absAff = QFileInfo(affPath).absoluteFilePath();
    const QString absDic = QFileInfo(dicPath).absoluteFilePath();
    const bool pathsChanged = (absAff != m_affPath || absDic != m_dicPath);

    ++m_loadGeneration;
    if (!loadHunspellHandle(absAff, absDic)) {
        return false;
    }

    m_affPath = absAff;
    m_dicPath = absDic;
    if (pathsChanged) {
        m_wordCache.clear();
    }
    m_pendingBlocks.clear();

    if (m_enabled) {
        if (m_targetDocument != nullptr) {
            if (document() != m_targetDocument) {
                setDocument(m_targetDocument);
            } else {
                rehighlight();
            }
        }
        touchActivity();
    }
    return true;
}

bool SpellChecker::configureDefaultDictionaryPaths(const QStringList& extraSearchDirs) {
    if (!m_systemLookupEnabled && extraSearchDirs.isEmpty()) {
        return false;
    }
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

    const bool pathsChanged = (selected->affPath != m_affPath || selected->dicPath != m_dicPath);
    m_affPath = selected->affPath;
    m_dicPath = selected->dicPath;
    if (pathsChanged) {
        m_wordCache.clear();
    }
    return true;
}

bool SpellChecker::loadDefaultDictionary(const QStringList& extraSearchDirs) {
    if (!configureDefaultDictionaryPaths(extraSearchDirs)) {
        return false;
    }
    return loadDictionary(m_affPath, m_dicPath);
}

bool SpellChecker::reloadDictionary() {
    if (!hasConfiguredDictionary()) {
        return false;
    }
    ++m_loadGeneration;
    if (!loadHunspellHandle(m_affPath, m_dicPath)) {
        return false;
    }
    if (m_enabled) {
        touchActivity();
    }
    return true;
}

void SpellChecker::reloadDictionaryAsync() {
    if (!m_enabled || m_hunspell != nullptr || !hasConfiguredDictionary()) {
        return;
    }
    startAsyncReload();
}

void SpellChecker::unloadDictionary(bool clearWordCache) {
    ++m_loadGeneration;
    if (m_idleUnloadTimer != nullptr) {
        m_idleUnloadTimer->stop();
    }
    if (m_loadWatcher != nullptr && !m_loadWatcher->isRunning()) {
        m_loadWatcher->setFuture(QFuture<AsyncLoadResult>{});
    }
    m_hunspell.reset();
    if (clearWordCache) {
        m_wordCache.clear();
        m_wordCache.squeeze();
        m_wordScratch = QString{};
        m_lowerScratch = QString{};
        m_pendingBlocks.clear();
    }
    trimProcessHeap();
}

bool SpellChecker::isDictionaryLoaded() const noexcept {
    return m_hunspell != nullptr;
}

bool SpellChecker::isAsyncLoadInFlight() const noexcept {
    return m_loadWatcher != nullptr && m_loadWatcher->isRunning();
}

bool SpellChecker::hasConfiguredDictionary() const {
    return isReadableRegularFile(m_affPath) && isReadableRegularFile(m_dicPath);
}

void SpellChecker::setIdleUnloadIntervalMs(int ms) {
    if (m_idleUnloadTimer == nullptr) {
        return;
    }
    const int clamped = ms > 0 ? ms : 0;
    m_idleUnloadTimer->setInterval(clamped);
    if (clamped == 0) {
        m_idleUnloadTimer->stop();
    } else if (m_enabled && m_hunspell) {
        m_idleUnloadTimer->start();
    }
}

int SpellChecker::idleUnloadIntervalMs() const noexcept {
    return m_idleUnloadTimer != nullptr ? m_idleUnloadTimer->interval() : 0;
}

void SpellChecker::setEnabled(bool enabled) {
    if (m_enabled == enabled) {
        return;
    }
    if (!enabled) {
        m_enabled = false;
        if (m_idleUnloadTimer != nullptr) {
            m_idleUnloadTimer->stop();
        }
        if (document() != nullptr) {
            setDocument(nullptr);
        }
        unloadDictionary(true);
        return;
    }

    if (!m_hunspell && !hasConfiguredDictionary() && m_systemLookupEnabled) {
        (void)configureDefaultDictionaryPaths();
    }

    m_enabled = true;
    if (m_targetDocument != nullptr) {
        if (document() != m_targetDocument) {
            setDocument(m_targetDocument);
        } else {
            rehighlight();
        }
    }
    if (m_hunspell) {
        touchActivity();
    } else if (hasConfiguredDictionary()) {
        startAsyncReload();
    }
}

bool SpellChecker::isEnabled() const noexcept {
    return m_enabled;
}

bool SpellChecker::ensureDictionaryLoadedSync() const {
    if (m_hunspell) {
        return true;
    }
    if (!m_enabled || !hasConfiguredDictionary()) {
        return false;
    }
    if (m_loadWatcher != nullptr && m_loadWatcher->isRunning()) {
        m_loadWatcher->waitForFinished();
        consumeAsyncLoadResult();
        if (m_hunspell) {
            return true;
        }
    }
    ++m_loadGeneration;
    return loadHunspellHandle(m_affPath, m_dicPath);
}

void SpellChecker::startAsyncReload() const {
    if (m_loadWatcher == nullptr || m_loadWatcher->isRunning() || !hasConfiguredDictionary()) {
        return;
    }

    const QString aff = m_affPath;
    const QString dic = m_dicPath;
    const std::uint64_t gen = ++m_loadGeneration;

    m_loadWatcher->setFuture(QtConcurrent::run(&m_loadPool, [aff, dic, gen]() -> AsyncLoadResult {
        AsyncLoadResult result;
        result.affPath = aff;
        result.dicPath = dic;
        result.generation = gen;

        const QByteArray affBytes = encodeHunspellPath(aff);
        const QByteArray dicBytes = encodeHunspellPath(dic);
        auto handle = std::make_unique<Hunspell>(affBytes.constData(), dicBytes.constData());
        if (handle) {
            result.isUtf8 = isUtf8EncodingName(handle->get_dic_encoding());
            result.hunspellHolder = std::make_shared<std::unique_ptr<Hunspell>>(std::move(handle));
        }
        return result;
    }));
}

void SpellChecker::consumeAsyncLoadResult() const {
    if (m_loadWatcher == nullptr || !m_loadWatcher->isFinished() ||
        m_loadWatcher->future().resultCount() <= 0) {
        return;
    }

    AsyncLoadResult loaded = m_loadWatcher->result();
    // Immediately clear the QFuture so it cannot retain any reference to the loaded dictionary.
    m_loadWatcher->setFuture(QFuture<AsyncLoadResult>{});

    std::unique_ptr<Hunspell> handle;
    if (loaded.hunspellHolder) {
        handle = std::move(*loaded.hunspellHolder);
    }

    if (!m_enabled || loaded.generation != m_loadGeneration || !handle) {
        handle.reset();
        trimProcessHeap();
        return;
    }

    m_hunspell = std::move(handle);
    m_isUtf8Dictionary = loaded.isUtf8;
    for (const QString& word : std::as_const(m_sessionWords)) {
        m_hunspell->add(encodeWord(word));
    }
    touchActivity();
}

void SpellChecker::onAsyncLoadFinished() {
    consumeAsyncLoadResult();
    if (!m_enabled || !m_hunspell) {
        return;
    }

    const QSet<int> pending = std::exchange(m_pendingBlocks, {});
    if (document() != nullptr && !pending.isEmpty()) {
        for (const int blockNumber : pending) {
            const QTextBlock block = document()->findBlockByNumber(blockNumber);
            if (block.isValid()) {
                rehighlightBlock(block);
            }
        }
    }
}

void SpellChecker::touchActivity() const {
    if (m_enabled && m_hunspell && m_idleUnloadTimer != nullptr &&
        m_idleUnloadTimer->interval() > 0) {
        m_idleUnloadTimer->start();
    }
}

bool SpellChecker::isWordMisspelled(const QString& word) const {
    const QString trimmed = word.trimmed();
    if (trimmed.isEmpty()) {
        return false;
    }
    if (!m_sessionWords.isEmpty() &&
        (m_sessionWords.contains(trimmed) || m_sessionWords.contains(trimmed.toLower()))) {
        return false;
    }
    if (const auto it = m_wordCache.constFind(trimmed); it != m_wordCache.constEnd()) {
        return it.value();
    }
    if (!m_hunspell) {
        if (m_enabled && hasConfiguredDictionary()) {
            startAsyncReload();
        }
        return false;
    }

    touchActivity();
    const bool misspelled = !m_hunspell->spell(encodeWord(trimmed));
    if (m_wordCache.size() >= kMaxWordCacheEntries) {
        m_wordCache.clear();
    }
    m_wordCache.insert(trimmed, misspelled);
    return misspelled;
}

QStringList SpellChecker::suggestions(const QString& word) const {
    QStringList result;
    if (!ensureDictionaryLoadedSync()) {
        return result;
    }
    touchActivity();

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
    m_wordCache.remove(trimmed);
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
        const QString appDataDir =
            QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (!appDataDir.isEmpty()) {
            searchDirs.append(QDir(appDataDir).filePath(QStringLiteral("dictionaries")));
        }
    }
#if !defined(Q_OS_WIN)
    searchDirs.append(QStringLiteral("/usr/share/hunspell"));
    searchDirs.append(QStringLiteral("/usr/share/myspell/dicts"));
    searchDirs.append(QStringLiteral("/usr/share/myspell"));
#endif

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
    if (!m_enabled || text.isEmpty()) {
        return;
    }

    const qsizetype len = text.size();
    qsizetype pos = 0;
    bool needsAsyncReload = false;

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
            if (hasDigit || wordLen < 2) {
                continue;
            }

            const QStringView wordView = QStringView(text).sliced(wordStart, wordLen);
            // Reuse scratch QString capacity to avoid per-word heap allocations in highlightBlock.
            m_wordScratch.assign(wordView);
            if (!m_sessionWords.isEmpty()) {
                if (m_sessionWords.contains(m_wordScratch)) {
                    continue;
                }
                m_lowerScratch.resize(wordLen);
                for (qsizetype k = 0; k < wordLen; ++k) {
                    m_lowerScratch[k] = wordView.at(k).toLower();
                }
                if (m_sessionWords.contains(m_lowerScratch)) {
                    continue;
                }
            }

            if (const auto it = m_wordCache.constFind(m_wordScratch);
                it != m_wordCache.constEnd()) {
                if (it.value()) {
                    setFormat(static_cast<int>(wordStart), static_cast<int>(wordLen),
                              m_misspelledFormat);
                }
                continue;
            }

            if (!m_hunspell) {
                needsAsyncReload = true;
                continue;
            }

            touchActivity();
            const bool misspelled = !m_hunspell->spell(encodeWord(m_wordScratch));
            if (m_wordCache.size() >= kMaxWordCacheEntries) {
                m_wordCache.clear();
            }
            m_wordCache.insert(wordView.toString(), misspelled);
            if (misspelled) {
                setFormat(static_cast<int>(wordStart), static_cast<int>(wordLen),
                          m_misspelledFormat);
            }
        }
    }

    if (needsAsyncReload && hasConfiguredDictionary()) {
        m_pendingBlocks.insert(currentBlock().blockNumber());
        startAsyncReload();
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
