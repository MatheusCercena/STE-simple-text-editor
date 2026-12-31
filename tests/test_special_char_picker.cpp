#include "ui/MainToolbar.h"
#include "ui/MainWindow.h"
#include "ui/NoteEditor.h"
#include "ui/SpecialCharPicker.h"

#include <QApplication>
#include <QColor>
#include <QHash>
#include <QMenu>
#include <QPalette>
#include <QPoint>
#include <QSet>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QTest>
#include <QTextCursor>
#include <QToolButton>

namespace {

class TestSpecialCharPicker : public QObject {
    Q_OBJECT

private slots:
    void testCuratedSetBoundsAndUniqueness() {
        const int count = ste::SpecialCharPicker::characterCount();
        QVERIFY2(count >= 150 && count <= 200,
                 qPrintable(QStringLiteral("Expected 150..200 symbols, got %1").arg(count)));

        const auto chars = ste::SpecialCharPicker::curatedCharacters();
        QCOMPARE(static_cast<int>(chars.size()), count);

        const QStringList categories = ste::SpecialCharPicker::categories();
        QVERIFY(categories.size() >= 5);

        QSet<QString> categorySet(categories.begin(), categories.end());
        QCOMPARE(categorySet.size(), categories.size());

        QSet<QString> seenSymbols;
        QHash<QString, int> categoryCounts;
        for (const ste::SpecialCharEntry& entry : chars) {
            const QString symbol = QString::fromUtf8(entry.symbol);
            const QString name = QString::fromUtf8(entry.name);
            const QString category = QString::fromUtf8(entry.category);

            QVERIFY(!symbol.isEmpty());
            QVERIFY(!name.isEmpty());
            QVERIFY(!category.isEmpty());
            QVERIFY2(categorySet.contains(category),
                     qPrintable(QStringLiteral("Unknown category: %1").arg(category)));
            QVERIFY2(!seenSymbols.contains(symbol),
                     qPrintable(QStringLiteral("Duplicate symbol: %1").arg(symbol)));

            seenSymbols.insert(symbol);
            categoryCounts[category] += 1;
        }

        for (const QString& cat : categories) {
            QVERIFY2(categoryCounts.value(cat, 0) > 0,
                     qPrintable(QStringLiteral("Empty category: %1").arg(cat)));
        }
    }

    void testPickerSelectionCategoriesAndDarkTheme() {
        ste::SpecialCharPicker picker;
        QCOMPARE(picker.characterButtons().size(), ste::SpecialCharPicker::characterCount());
        QCOMPARE(picker.categoryButtons().size(), ste::SpecialCharPicker::categories().size());
        QCOMPARE(picker.activeCategory(), ste::SpecialCharPicker::categories().first());

        // Verify pure-black dark theme styling.
        QCOMPARE(picker.palette().color(QPalette::Window), QColor(Qt::black));
        QCOMPARE(picker.palette().color(QPalette::Base), QColor(Qt::black));
        QVERIFY(picker.styleSheet().contains(QStringLiteral("#000000")));

        // Category switching via API and button click.
        picker.selectCategory(QStringLiteral("Math"));
        QCOMPARE(picker.activeCategory(), QStringLiteral("Math"));

        QToolButton* currencyCatBtn = nullptr;
        for (QToolButton* btn : picker.categoryButtons()) {
            if (btn->property("categoryName").toString() == QStringLiteral("Currency")) {
                currencyCatBtn = btn;
                break;
            }
        }
        QVERIFY(currencyCatBtn != nullptr);
        currencyCatBtn->click();
        QCOMPARE(picker.activeCategory(), QStringLiteral("Currency"));

        // Clicking a character button emits characterSelected with the exact symbol.
        QToolButton* euroBtn = nullptr;
        for (QToolButton* btn : picker.characterButtons()) {
            if (btn->property("specialChar").toString() == QStringLiteral("\u20AC")) {
                euroBtn = btn;
                break;
            }
        }
        QVERIFY(euroBtn != nullptr);
        QVERIFY(!euroBtn->toolTip().isEmpty());
        QVERIFY(!euroBtn->accessibleName().isEmpty());

        QSignalSpy spy(&picker, &ste::SpecialCharPicker::characterSelected);
        euroBtn->click();
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("\u20AC"));
    }

    void testToolbarPopupClosesOnSelection() {
        ste::MainToolbar toolbar;
        QVERIFY(toolbar.specialCharButton() != nullptr);
        QVERIFY(toolbar.specialCharMenu() != nullptr);
        // Picker widget tree must be lazily deferred until opened or explicitly accessed.
        QVERIFY(!toolbar.hasSpecialCharPicker());
        QCOMPARE(toolbar.specialCharButton()->menu(), toolbar.specialCharMenu());

        QSignalSpy spy(&toolbar, &ste::MainToolbar::specialCharacterSelected);
        toolbar.specialCharMenu()->popup(QPoint(10, 10));
        QVERIFY(toolbar.specialCharMenu()->isVisible());
        QVERIFY(toolbar.hasSpecialCharPicker());
        QVERIFY(toolbar.specialCharPicker() != nullptr);

        QToolButton* arrowBtn = nullptr;
        for (QToolButton* btn : toolbar.specialCharPicker()->characterButtons()) {
            if (btn->property("specialChar").toString() == QStringLiteral("\u2192")) {
                arrowBtn = btn;
                break;
            }
        }
        QVERIFY(arrowBtn != nullptr);
        arrowBtn->click();

        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("\u2192"));
        QVERIFY(!toolbar.specialCharMenu()->isVisible());
    }

    void testMainWindowInsertAtCursorAndUndo() {
        ste::MainWindow window;
        QVERIFY(!window.isAnimated());
        QCOMPARE(window.palette().color(QPalette::Window), QColor(Qt::black));

        ste::NoteEditor* editor = window.noteEditor();
        ste::MainToolbar* toolbar = window.mainToolbar();
        QVERIFY(editor != nullptr);
        QVERIFY(toolbar != nullptr);
        QVERIFY(toolbar->specialCharPicker() != nullptr);

        editor->setPlainText(QStringLiteral("Hello world"));
        QTextCursor cursor = editor->textCursor();
        cursor.setPosition(6); // Between "Hello " and "world".
        editor->setTextCursor(cursor);

        QToolButton* arrowBtn = nullptr;
        for (QToolButton* btn : toolbar->specialCharPicker()->characterButtons()) {
            if (btn->property("specialChar").toString() == QStringLiteral("\u2192")) {
                arrowBtn = btn;
                break;
            }
        }
        QVERIFY(arrowBtn != nullptr);
        arrowBtn->click();

        QCOMPARE(editor->toPlainText(), QStringLiteral("Hello \u2192world"));
        QCOMPARE(editor->textCursor().position(), 7);

        // Undo removes the inserted symbol cleanly; Redo restores it.
        editor->undo();
        QCOMPARE(editor->toPlainText(), QStringLiteral("Hello world"));
        editor->redo();
        QCOMPARE(editor->toPlainText(), QStringLiteral("Hello \u2192world"));
    }
};

} // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    TestSpecialCharPicker tc;
    return QTest::qExec(&tc, argc, argv);
}

#include "test_special_char_picker.moc"
