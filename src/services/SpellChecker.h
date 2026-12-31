#pragma once

#include <QFutureWatcher>
#include <QHash>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>
#include <QThreadPool>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class Hunspell;
class QTextDocument;
class QTimer;

namespace ste {

struct DictionaryInfo {
    QString locale;
    QString affPath;
    QString dicPath;
};

class SpellChecker : public QSyntaxHighlighter {
    Q_OBJECT

public:
    static constexpr int kDefaultIdleUnloadMs = 20'000;
    static constexpr int kMaxWordCacheEntries = 2048;

    explicit SpellChecker(QTextDocument* parent = nullptr);
    ~SpellChecker() override;

    void setTargetDocument(QTextDocument* doc);
    QTextDocument* targetDocument() const noexcept;

    bool loadDictionary(const QString& affPath, const QString& dicPath);
    bool loadDefaultDictionary(const QStringList& extraSearchDirs = {});
    bool reloadDictionary();
    void reloadDictionaryAsync();
    void unloadDictionary(bool clearWordCache = false);
    bool isDictionaryLoaded() const noexcept;
    bool isAsyncLoadInFlight() const noexcept;
    bool hasConfiguredDictionary() const;

    void setSystemDictionaryLookupEnabled(bool enabled) noexcept {
        m_systemLookupEnabled = enabled;
    }
    bool isSystemDictionaryLookupEnabled() const noexcept { return m_systemLookupEnabled; }

    void setIdleUnloadIntervalMs(int ms);
    int idleUnloadIntervalMs() const noexcept;

    void setEnabled(bool enabled);
    bool isEnabled() const noexcept;

    bool isWordMisspelled(const QString& word) const;
    QStringList suggestions(const QString& word) const;
    void addWord(const QString& word);

    QString affPath() const noexcept { return m_affPath; }
    QString dicPath() const noexcept { return m_dicPath; }

    static std::vector<DictionaryInfo>
    discoverSystemDictionaries(const QStringList& extraSearchDirs = {});

protected:
    void highlightBlock(const QString& text) override;

private:
    struct AsyncLoadResult {
        std::shared_ptr<std::unique_ptr<Hunspell>> hunspellHolder;
        QString affPath;
        QString dicPath;
        bool isUtf8 = true;
        std::uint64_t generation = 0;
    };

    bool configureDefaultDictionaryPaths(const QStringList& extraSearchDirs = {});
    bool loadHunspellHandle(const QString& affPath, const QString& dicPath) const;
    bool ensureDictionaryLoadedSync() const;
    void startAsyncReload() const;
    void consumeAsyncLoadResult() const;
    void onAsyncLoadFinished();
    void touchActivity() const;
    std::string encodeWord(const QString& word) const;
    QString decodeWord(const std::string& word) const;

    mutable std::unique_ptr<Hunspell> m_hunspell;
    mutable bool m_isUtf8Dictionary = true;
    mutable QHash<QString, bool> m_wordCache;
    mutable QString m_wordScratch;
    mutable QString m_lowerScratch;
    mutable QSet<int> m_pendingBlocks;
    mutable std::uint64_t m_loadGeneration = 0;
    mutable QThreadPool m_loadPool;
    mutable QFutureWatcher<AsyncLoadResult>* m_loadWatcher = nullptr;
    QPointer<QTextDocument> m_targetDocument;
    QTimer* m_idleUnloadTimer = nullptr;
    QString m_affPath;
    QString m_dicPath;
    bool m_enabled = false;
    bool m_systemLookupEnabled = true;
    QSet<QString> m_sessionWords;
    QTextCharFormat m_misspelledFormat;
};

} // namespace ste
