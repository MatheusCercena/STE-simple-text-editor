#pragma once

#include <QString>
#include <QStringList>
#include <QSyntaxHighlighter>

class QTextDocument;

namespace ste {

class SpellChecker : public QSyntaxHighlighter {
    Q_OBJECT

public:
    explicit SpellChecker(QTextDocument* parent);

    bool loadDictionary(const QString& affPath, const QString& dicPath);
    void setEnabled(bool enabled);
    QStringList suggestions(const QString& word) const;

protected:
    void highlightBlock(const QString& text) override;
};

} // namespace ste
