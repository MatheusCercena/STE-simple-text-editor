#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QWidget>

#include <span>
#include <string_view>

class QStackedWidget;
class QToolButton;

namespace ste {

struct SpecialCharEntry {
    std::string_view symbol;
    std::string_view name;
    std::string_view category;
};

class SpecialCharPicker : public QWidget {
    Q_OBJECT

public:
    explicit SpecialCharPicker(QWidget* parent = nullptr);

    // Compile-time curated table (FR-16: strictly 150-200 useful symbols, no full Unicode map).
    static std::span<const SpecialCharEntry> curatedCharacters() noexcept;
    static QStringList categories();
    static int characterCount() noexcept;

    QString activeCategory() const;
    void selectCategory(const QString& category);
    QList<QToolButton*> categoryButtons() const;
    QList<QToolButton*> characterButtons() const;

signals:
    void characterSelected(const QString& ch);

private:
    QStackedWidget* m_pages = nullptr;
    QList<QToolButton*> m_categoryButtons;
    QList<QToolButton*> m_characterButtons;
};

} // namespace ste
