#include "ui/SpecialCharPicker.h"

#include <QColor>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QPalette>
#include <QStackedWidget>
#include <QString>
#include <QStringList>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

#include <array>

namespace ste {

namespace {

constexpr int kGridColumns = 8;
constexpr int kCharButtonSize = 28;
constexpr int kCategoryButtonHeight = 24;

// Curated set of 176 useful special characters across 7 categories (FR-16: 150-200 symbols).
constexpr std::array<SpecialCharEntry, 176> kCuratedSpecialChars = {{
    // Arrows (28)
    {"\u2190", "Left arrow", "Arrows"},
    {"\u2192", "Right arrow", "Arrows"},
    {"\u2191", "Up arrow", "Arrows"},
    {"\u2193", "Down arrow", "Arrows"},
    {"\u2194", "Left right arrow", "Arrows"},
    {"\u2195", "Up down arrow", "Arrows"},
    {"\u2196", "North west arrow", "Arrows"},
    {"\u2197", "North east arrow", "Arrows"},
    {"\u2198", "South east arrow", "Arrows"},
    {"\u2199", "South west arrow", "Arrows"},
    {"\u21D0", "Left double arrow", "Arrows"},
    {"\u21D2", "Right double arrow", "Arrows"},
    {"\u21D1", "Up double arrow", "Arrows"},
    {"\u21D3", "Down double arrow", "Arrows"},
    {"\u21D4", "Left right double arrow", "Arrows"},
    {"\u21D5", "Up down double arrow", "Arrows"},
    {"\u21A9", "Left arrow with hook", "Arrows"},
    {"\u21AA", "Right arrow with hook", "Arrows"},
    {"\u21B5", "Return arrow", "Arrows"},
    {"\u21BA", "Counterclockwise arrow", "Arrows"},
    {"\u21BB", "Clockwise arrow", "Arrows"},
    {"\u21C4", "Right over left arrows", "Arrows"},
    {"\u21C5", "Up beside down arrows", "Arrows"},
    {"\u21C6", "Left over right arrows", "Arrows"},
    {"\u279C", "Heavy round-tipped right arrow", "Arrows"},
    {"\u2794", "Heavy wide-headed right arrow", "Arrows"},
    {"\u27A4", "Black right arrowhead", "Arrows"},
    {"\u27F6", "Long right arrow", "Arrows"},

    // Math (32)
    {"\u00B1", "Plus-minus", "Math"},
    {"\u2213", "Minus-plus", "Math"},
    {"\u00D7", "Multiplication sign", "Math"},
    {"\u00F7", "Division sign", "Math"},
    {"\u2260", "Not equal to", "Math"},
    {"\u2248", "Almost equal to", "Math"},
    {"\u2261", "Identical to", "Math"},
    {"\u2262", "Not identical to", "Math"},
    {"\u2264", "Less than or equal to", "Math"},
    {"\u2265", "Greater than or equal to", "Math"},
    {"\u226A", "Much less than", "Math"},
    {"\u226B", "Much greater than", "Math"},
    {"\u221E", "Infinity", "Math"},
    {"\u221A", "Square root", "Math"},
    {"\u221B", "Cube root", "Math"},
    {"\u2211", "Summation", "Math"},
    {"\u220F", "N-ary product", "Math"},
    {"\u222B", "Integral", "Math"},
    {"\u2202", "Partial differential", "Math"},
    {"\u2207", "Nabla", "Math"},
    {"\u00B0", "Degree sign", "Math"},
    {"\u2032", "Prime", "Math"},
    {"\u2033", "Double prime", "Math"},
    {"\u2030", "Per mille", "Math"},
    {"\u221D", "Proportional to", "Math"},
    {"\u2220", "Angle", "Math"},
    {"\u22A5", "Perpendicular", "Math"},
    {"\u2225", "Parallel to", "Math"},
    {"\u22C5", "Dot operator", "Math"},
    {"\u00BC", "One quarter", "Math"},
    {"\u00BD", "One half", "Math"},
    {"\u00BE", "Three quarters", "Math"},

    // Bullets (20)
    {"\u2022", "Bullet", "Bullets"},
    {"\u25E6", "White bullet", "Bullets"},
    {"\u25AA", "Black small square", "Bullets"},
    {"\u25AB", "White small square", "Bullets"},
    {"\u25A0", "Black square", "Bullets"},
    {"\u25A1", "White square", "Bullets"},
    {"\u25C6", "Black diamond", "Bullets"},
    {"\u25C7", "White diamond", "Bullets"},
    {"\u25B8", "Black right small triangle", "Bullets"},
    {"\u25B9", "White right small triangle", "Bullets"},
    {"\u2023", "Triangular bullet", "Bullets"},
    {"\u2043", "Hyphen bullet", "Bullets"},
    {"\u25C9", "Fisheye", "Bullets"},
    {"\u25CB", "White circle", "Bullets"},
    {"\u25CF", "Black circle", "Bullets"},
    {"\u2605", "Black star", "Bullets"},
    {"\u2606", "White star", "Bullets"},
    {"\u2756", "Black diamond minus white X", "Bullets"},
    {"\u2726", "Black four-pointed star", "Bullets"},
    {"\u2727", "White four-pointed star", "Bullets"},

    // Typography (24)
    {"\u2014", "Em dash", "Typography"},
    {"\u2013", "En dash", "Typography"},
    {"\u2026", "Horizontal ellipsis", "Typography"},
    {"\u00B7", "Middle dot", "Typography"},
    {"\u00AB", "Left guillemet", "Typography"},
    {"\u00BB", "Right guillemet", "Typography"},
    {"\u2039", "Single left guillemet", "Typography"},
    {"\u203A", "Single right guillemet", "Typography"},
    {"\u201C", "Left double quotation mark", "Typography"},
    {"\u201D", "Right double quotation mark", "Typography"},
    {"\u2018", "Left single quotation mark", "Typography"},
    {"\u2019", "Right single quotation mark", "Typography"},
    {"\u00A7", "Section sign", "Typography"},
    {"\u00B6", "Pilcrow sign", "Typography"},
    {"\u2020", "Dagger", "Typography"},
    {"\u2021", "Double dagger", "Typography"},
    {"\u00A9", "Copyright sign", "Typography"},
    {"\u00AE", "Registered sign", "Typography"},
    {"\u2122", "Trade mark sign", "Typography"},
    {"\u2116", "Numero sign", "Typography"},
    {"\u00A1", "Inverted exclamation mark", "Typography"},
    {"\u00BF", "Inverted question mark", "Typography"},
    {"\u00B2", "Superscript two", "Typography"},
    {"\u00B3", "Superscript three", "Typography"},

    // Currency (16)
    {"\u20AC", "Euro sign", "Currency"},
    {"\u00A3", "Pound sign", "Currency"},
    {"\u00A5", "Yen sign", "Currency"},
    {"\u00A2", "Cent sign", "Currency"},
    {"\u00A4", "Currency sign", "Currency"},
    {"\u20B9", "Indian rupee sign", "Currency"},
    {"\u20A9", "Won sign", "Currency"},
    {"\u20BD", "Ruble sign", "Currency"},
    {"\u20BA", "Turkish lira sign", "Currency"},
    {"\u20B4", "Hryvnia sign", "Currency"},
    {"\u20AA", "New sheqel sign", "Currency"},
    {"\u20AB", "Dong sign", "Currency"},
    {"\u20B1", "Peso sign", "Currency"},
    {"\u0E3F", "Thai baht sign", "Currency"},
    {"\u20A1", "Colon sign", "Currency"},
    {"\u20BF", "Bitcoin sign", "Currency"},

    // Greek & Logic (36)
    {"\u03B1", "Greek small alpha", "Greek & Logic"},
    {"\u03B2", "Greek small beta", "Greek & Logic"},
    {"\u03B3", "Greek small gamma", "Greek & Logic"},
    {"\u03B4", "Greek small delta", "Greek & Logic"},
    {"\u03B5", "Greek small epsilon", "Greek & Logic"},
    {"\u03B6", "Greek small zeta", "Greek & Logic"},
    {"\u03B7", "Greek small eta", "Greek & Logic"},
    {"\u03B8", "Greek small theta", "Greek & Logic"},
    {"\u03BB", "Greek small lambda", "Greek & Logic"},
    {"\u03BC", "Greek small mu", "Greek & Logic"},
    {"\u03C0", "Greek small pi", "Greek & Logic"},
    {"\u03C1", "Greek small rho", "Greek & Logic"},
    {"\u03C3", "Greek small sigma", "Greek & Logic"},
    {"\u03C4", "Greek small tau", "Greek & Logic"},
    {"\u03C6", "Greek small phi", "Greek & Logic"},
    {"\u03C8", "Greek small psi", "Greek & Logic"},
    {"\u03C9", "Greek small omega", "Greek & Logic"},
    {"\u0393", "Greek capital gamma", "Greek & Logic"},
    {"\u0394", "Greek capital delta", "Greek & Logic"},
    {"\u0398", "Greek capital theta", "Greek & Logic"},
    {"\u039B", "Greek capital lambda", "Greek & Logic"},
    {"\u03A0", "Greek capital pi", "Greek & Logic"},
    {"\u03A3", "Greek capital sigma", "Greek & Logic"},
    {"\u03A6", "Greek capital phi", "Greek & Logic"},
    {"\u03A8", "Greek capital psi", "Greek & Logic"},
    {"\u03A9", "Greek capital omega", "Greek & Logic"},
    {"\u2200", "For all", "Greek & Logic"},
    {"\u2203", "There exists", "Greek & Logic"},
    {"\u2208", "Element of", "Greek & Logic"},
    {"\u2209", "Not an element of", "Greek & Logic"},
    {"\u2282", "Subset of", "Greek & Logic"},
    {"\u2283", "Superset of", "Greek & Logic"},
    {"\u222A", "Union", "Greek & Logic"},
    {"\u2229", "Intersection", "Greek & Logic"},
    {"\u2205", "Empty set", "Greek & Logic"},
    {"\u00AC", "Not sign", "Greek & Logic"},

    // Symbols (20)
    {"\u2713", "Check mark", "Symbols"},
    {"\u2714", "Heavy check mark", "Symbols"},
    {"\u2717", "Ballot X", "Symbols"},
    {"\u2718", "Heavy ballot X", "Symbols"},
    {"\u2610", "Ballot box", "Symbols"},
    {"\u2611", "Ballot box with check", "Symbols"},
    {"\u2612", "Ballot box with X", "Symbols"},
    {"\u26A0", "Warning sign", "Symbols"},
    {"\u26A1", "High voltage", "Symbols"},
    {"\u2139", "Information source", "Symbols"},
    {"\u2318", "Command key", "Symbols"},
    {"\u2325", "Option key", "Symbols"},
    {"\u21E7", "Shift key", "Symbols"},
    {"\u2303", "Control key", "Symbols"},
    {"\u23CE", "Return symbol", "Symbols"},
    {"\u232B", "Erase to the left", "Symbols"},
    {"\u2660", "Black spade suit", "Symbols"},
    {"\u2663", "Black club suit", "Symbols"},
    {"\u2665", "Black heart suit", "Symbols"},
    {"\u2666", "Black diamond suit", "Symbols"},
}};

constexpr std::array<std::string_view, 7> kCategories = {
    "Arrows", "Math", "Bullets", "Typography", "Currency", "Greek & Logic", "Symbols",
};

} // namespace

SpecialCharPicker::SpecialCharPicker(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("specialCharPicker"));
    setAccessibleName(QStringLiteral("Special character picker"));

    QPalette darkPalette = palette();
    darkPalette.setColor(QPalette::Window, QColor(Qt::black));
    darkPalette.setColor(QPalette::Base, QColor(Qt::black));
    darkPalette.setColor(QPalette::Button, QColor(Qt::black));
    darkPalette.setColor(QPalette::WindowText, QColor(Qt::white));
    darkPalette.setColor(QPalette::ButtonText, QColor(Qt::white));
    darkPalette.setColor(QPalette::Text, QColor(Qt::white));
    darkPalette.setColor(QPalette::Highlight, QColor(0x22, 0x22, 0x22));
    darkPalette.setColor(QPalette::HighlightedText, QColor(Qt::white));
    setPalette(darkPalette);
    setAutoFillBackground(true);

    setStyleSheet(QStringLiteral("QWidget#specialCharPicker {"
                                 "  background-color: #000000;"
                                 "  color: #FFFFFF;"
                                 "}"
                                 "QWidget#specialCharCategoryBar {"
                                 "  background-color: #000000;"
                                 "  border-bottom: 1px solid #1F1F1F;"
                                 "}"
                                 "QToolButton[specialCharCategory=\"true\"] {"
                                 "  background-color: #000000;"
                                 "  color: #AAAAAA;"
                                 "  border: 1px solid transparent;"
                                 "  border-radius: 3px;"
                                 "  padding: 2px 6px;"
                                 "  font-size: 11px;"
                                 "}"
                                 "QToolButton[specialCharCategory=\"true\"]:hover {"
                                 "  background-color: #1A1A1A;"
                                 "  color: #FFFFFF;"
                                 "}"
                                 "QToolButton[specialCharCategory=\"true\"]:checked {"
                                 "  background-color: #222222;"
                                 "  color: #FFFFFF;"
                                 "  border-color: #3A3A3A;"
                                 "}"
                                 "QToolButton[specialCharButton=\"true\"] {"
                                 "  background-color: #000000;"
                                 "  color: #FFFFFF;"
                                 "  border: 1px solid transparent;"
                                 "  border-radius: 3px;"
                                 "  font-size: 14px;"
                                 "}"
                                 "QToolButton[specialCharButton=\"true\"]:hover {"
                                 "  background-color: #222222;"
                                 "  border-color: #3A3A3A;"
                                 "}"
                                 "QToolButton[specialCharButton=\"true\"]:pressed {"
                                 "  background-color: #333333;"
                                 "}"));

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(6, 6, 6, 6);
    rootLayout->setSpacing(6);

    auto* categoryBar = new QWidget(this);
    categoryBar->setObjectName(QStringLiteral("specialCharCategoryBar"));
    auto* categoryLayout = new QHBoxLayout(categoryBar);
    categoryLayout->setContentsMargins(0, 0, 0, 4);
    categoryLayout->setSpacing(2);

    m_pages = new QStackedWidget(this);
    m_pages->setObjectName(QStringLiteral("specialCharPages"));

    const QStringList cats = categories();
    for (int catIndex = 0; catIndex < cats.size(); ++catIndex) {
        const QString& catName = cats.at(catIndex);

        auto* catButton = new QToolButton(categoryBar);
        catButton->setObjectName(QStringLiteral("specialCharCategory_%1").arg(catIndex));
        catButton->setProperty("specialCharCategory", true);
        catButton->setProperty("categoryName", catName);
        catButton->setText(catName);
        catButton->setAccessibleName(QStringLiteral("Category: %1").arg(catName));
        catButton->setCheckable(true);
        catButton->setAutoExclusive(true);
        catButton->setAutoRaise(true);
        catButton->setFixedHeight(kCategoryButtonHeight);
        connect(catButton, &QToolButton::clicked, this, [this, catIndex]() {
            if (m_pages != nullptr) {
                m_pages->setCurrentIndex(catIndex);
            }
        });
        categoryLayout->addWidget(catButton);
        m_categoryButtons.push_back(catButton);

        auto* page = new QWidget(m_pages);
        page->setObjectName(QStringLiteral("specialCharPage_%1").arg(catIndex));
        auto* grid = new QGridLayout(page);
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setSpacing(2);

        int idxInCategory = 0;
        for (const SpecialCharEntry& entry : kCuratedSpecialChars) {
            if (QString::fromUtf8(entry.category) != catName) {
                continue;
            }
            const QString symbol = QString::fromUtf8(entry.symbol);
            const QString name = QString::fromUtf8(entry.name);

            auto* btn = new QToolButton(page);
            btn->setProperty("specialCharButton", true);
            btn->setProperty("specialChar", symbol);
            btn->setText(symbol);
            btn->setToolTip(QStringLiteral("%1 (%2)").arg(name, symbol));
            btn->setAccessibleName(name);
            btn->setAutoRaise(true);
            btn->setFixedSize(kCharButtonSize, kCharButtonSize);
            connect(btn, &QToolButton::clicked, this,
                    [this, symbol]() { emit characterSelected(symbol); });

            const int row = idxInCategory / kGridColumns;
            const int col = idxInCategory % kGridColumns;
            grid->addWidget(btn, row, col);
            m_characterButtons.push_back(btn);
            ++idxInCategory;
        }
        grid->setRowStretch((idxInCategory + kGridColumns - 1) / kGridColumns, 1);
        grid->setColumnStretch(kGridColumns, 1);
        m_pages->addWidget(page);
    }
    categoryLayout->addStretch(1);

    rootLayout->addWidget(categoryBar);
    rootLayout->addWidget(m_pages);

    if (!m_categoryButtons.isEmpty()) {
        m_categoryButtons.first()->setChecked(true);
        m_pages->setCurrentIndex(0);
    }
}

std::span<const SpecialCharEntry> SpecialCharPicker::curatedCharacters() noexcept {
    return kCuratedSpecialChars;
}

QStringList SpecialCharPicker::categories() {
    QStringList list;
    list.reserve(static_cast<qsizetype>(kCategories.size()));
    for (const std::string_view cat : kCategories) {
        list.push_back(QString::fromUtf8(cat));
    }
    return list;
}

int SpecialCharPicker::characterCount() noexcept {
    return static_cast<int>(kCuratedSpecialChars.size());
}

QString SpecialCharPicker::activeCategory() const {
    if (m_pages == nullptr) {
        return {};
    }
    const int idx = m_pages->currentIndex();
    if (idx < 0 || idx >= m_categoryButtons.size()) {
        return {};
    }
    return m_categoryButtons.at(idx)->property("categoryName").toString();
}

void SpecialCharPicker::selectCategory(const QString& category) {
    for (int i = 0; i < m_categoryButtons.size(); ++i) {
        if (m_categoryButtons.at(i)->property("categoryName").toString() == category) {
            m_categoryButtons.at(i)->setChecked(true);
            if (m_pages != nullptr) {
                m_pages->setCurrentIndex(i);
            }
            return;
        }
    }
}

QList<QToolButton*> SpecialCharPicker::categoryButtons() const {
    return m_categoryButtons;
}

QList<QToolButton*> SpecialCharPicker::characterButtons() const {
    return m_characterButtons;
}

} // namespace ste
