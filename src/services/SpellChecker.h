#pragma once

#include <QSet>
#include <QString>
#include <QStringList>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>

#include <memory>
#include <vector>

class Hunspell;
class QTextDocument;

namespace ste {

struct DictionaryInfo {
    QString locale;
    QString affPath;
    QString dicPath;
};

class SpellChecker : public QSyntaxHighlighter {
    Q_OBJECT

public:
    explicit SpellChecker(QTextDocument* parent = nullptr);
    ~SpellChecker() override;

    bool loadDictionary(const QString& affPath, const QString& dicPath);
    bool loadDefaultDictionary(const QStringList& extraSearchDirs = {});
    bool isDictionaryLoaded() const noexcept;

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
    std::string encodeWord(const QString& word) const;
    QString decodeWord(const std::string& word) const;

    std::unique_ptr<Hunspell> m_hunspell;
    QString m_affPath;
    QString m_dicPath;
    bool m_isUtf8Dictionary = true;
    bool m_enabled = false;
    QSet<QString> m_sessionWords;
    QTextCharFormat m_misspelledFormat;
};

} // namespace ste
