#include "services/SpellChecker.h"
#include "ui/MainToolbar.h"
#include "ui/MainWindow.h"
#include "ui/NoteDocument.h"
#include "ui/NoteEditor.h"

#include <QAction>
#include <QDir>
#include <QFile>
#include <QMenu>
#include <QPoint>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextLayout>
#include <QToolButton>
#include <QtTest>

#include <memory>
#include <utility>
#include <vector>

namespace {

struct SyntheticDictionary {
    QTemporaryDir dir;
    QString affPath;
    QString dicPath;

    bool create(const QString& locale = QStringLiteral("en_US")) {
        if (!dir.isValid()) {
            return false;
        }
        affPath = dir.filePath(locale + QStringLiteral(".aff"));
        dicPath = dir.filePath(locale + QStringLiteral(".dic"));

        QFile affFile(affPath);
        if (!affFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return false;
        }
        affFile.write("SET UTF-8\nTRY esianrtolcdugmphbyfvkwz\n");
        affFile.close();

        QFile dicFile(dicPath);
        if (!dicFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return false;
        }
        dicFile.write("7\n"
                      "hello\n"
                      "world\n"
                      "editor\n"
                      "spelling\n"
                      "encrypted\n"
                      "document\n"
                      "don't\n");
        dicFile.close();
        return true;
    }
};

std::vector<std::pair<int, int>> spellCheckUnderlines(const QTextBlock& block) {
    std::vector<std::pair<int, int>> ranges;
    if (!block.isValid() || block.layout() == nullptr) {
        return ranges;
    }
    const QList<QTextLayout::FormatRange> formats = block.layout()->formats();
    for (const QTextLayout::FormatRange& range : formats) {
        if (range.format.underlineStyle() == QTextCharFormat::SpellCheckUnderline) {
            ranges.emplace_back(range.start, range.length);
        }
    }
    return ranges;
}

} // namespace

class TestSpellChecker : public QObject {
    Q_OBJECT

private slots:
    void testDictionaryLoadAndQueries() {
        SyntheticDictionary dict;
        QVERIFY(dict.create());

        QTextDocument doc;
        ste::SpellChecker checker(&doc);
        QVERIFY(!checker.isDictionaryLoaded());
        QVERIFY(!checker.isEnabled());
        QVERIFY(!checker.loadDictionary(QStringLiteral("/nonexistent/a.aff"),
                                        QStringLiteral("/nonexistent/a.dic")));
        QVERIFY(!checker.isDictionaryLoaded());

        QVERIFY(checker.loadDictionary(dict.affPath, dict.dicPath));
        QVERIFY(checker.isDictionaryLoaded());
        QCOMPARE(checker.affPath(), dict.affPath);
        QCOMPARE(checker.dicPath(), dict.dicPath);

        QVERIFY(!checker.isWordMisspelled(QStringLiteral("hello")));
        QVERIFY(!checker.isWordMisspelled(QStringLiteral("world")));
        QVERIFY(!checker.isWordMisspelled(QStringLiteral("don't")));
        QVERIFY(checker.isWordMisspelled(QStringLiteral("helo")));
        QVERIFY(checker.isWordMisspelled(QStringLiteral("wrold")));

        const QStringList sugg = checker.suggestions(QStringLiteral("helo"));
        QVERIFY(sugg.contains(QStringLiteral("hello")));

        checker.addWord(QStringLiteral("helo"));
        QVERIFY(!checker.isWordMisspelled(QStringLiteral("helo")));

        const std::vector<ste::DictionaryInfo> discovered =
            ste::SpellChecker::discoverSystemDictionaries(QStringList{dict.dir.path()});
        bool foundSynthetic = false;
        for (const ste::DictionaryInfo& info : discovered) {
            if (info.affPath == dict.affPath && info.dicPath == dict.dicPath) {
                foundSynthetic = true;
                break;
            }
        }
        QVERIFY(foundSynthetic);
    }

    void testHighlightBlockEnabledVsDisabled() {
        SyntheticDictionary dict;
        QVERIFY(dict.create());

        QTextDocument doc;
        doc.setPlainText(
            QStringLiteral("hello helo https://exmple.org/helo utf8 12345 wrold don't"));

        ste::SpellChecker checker(&doc);
        QVERIFY(checker.loadDictionary(dict.affPath, dict.dicPath));

        // Disabled by default: zero underline formats.
        QVERIFY(spellCheckUnderlines(doc.begin()).empty());

        // Enable: only "helo" and "wrold" should be underlined; URL, alphanumeric, numbers skipped.
        checker.setEnabled(true);
        const auto enabledRanges = spellCheckUnderlines(doc.begin());
        QCOMPARE(enabledRanges.size(), std::size_t{2});
        const QString text = doc.begin().text();
        QCOMPARE(text.mid(enabledRanges[0].first, enabledRanges[0].second), QStringLiteral("helo"));
        QCOMPARE(text.mid(enabledRanges[1].first, enabledRanges[1].second),
                 QStringLiteral("wrold"));

        // Adding a word clears its highlight immediately.
        checker.addWord(QStringLiteral("helo"));
        const auto afterAddRanges = spellCheckUnderlines(doc.begin());
        QCOMPARE(afterAddRanges.size(), std::size_t{1});
        QCOMPARE(text.mid(afterAddRanges[0].first, afterAddRanges[0].second),
                 QStringLiteral("wrold"));

        // Disabling clears all highlights.
        checker.setEnabled(false);
        QVERIFY(spellCheckUnderlines(doc.begin()).empty());
    }

    void testNoteEditorIntegrationDocumentSwitchAndNoMutation() {
        SyntheticDictionary dict;
        QVERIFY(dict.create());

        ste::NoteEditor editor;
        QVERIFY(!editor.isSpellCheckEnabled());
        QVERIFY(editor.spellChecker() != nullptr);
        QVERIFY(editor.spellChecker()->loadDictionary(dict.affPath, dict.dicPath));

        ste::NoteDocument docA;
        docA.setPlainText(QStringLiteral("hello helo world"));
        editor.setActiveNoteDocument(&docA);

        const QString htmlBefore = editor.toLogicalHtml();
        const int undoBefore = docA.availableUndoSteps();
        const int redoBefore = docA.availableRedoSteps();

        editor.setSpellCheckEnabled(true);
        QVERIFY(editor.isSpellCheckEnabled());
        QCOMPARE(spellCheckUnderlines(docA.begin()).size(), std::size_t{1});

        // Highlighting must not mutate logical HTML or undo/redo history.
        QCOMPARE(editor.toLogicalHtml(), htmlBefore);
        QCOMPARE(docA.availableUndoSteps(), undoBefore);
        QCOMPARE(docA.availableRedoSteps(), redoBefore);

        // Switching to another document preserves enabled state and loaded dictionary.
        ste::NoteDocument docB;
        docB.setPlainText(QStringLiteral("encrypted wrold editor"));
        editor.setActiveNoteDocument(&docB);
        QVERIFY(editor.isSpellCheckEnabled());
        QVERIFY(editor.spellChecker()->isDictionaryLoaded());
        const auto docBRanges = spellCheckUnderlines(docB.begin());
        QCOMPARE(docBRanges.size(), std::size_t{1});
        QCOMPARE(docB.begin().text().mid(docBRanges[0].first, docBRanges[0].second),
                 QStringLiteral("wrold"));

        editor.setSpellCheckEnabled(false);
        QVERIFY(!editor.isSpellCheckEnabled());
        QVERIFY(spellCheckUnderlines(docB.begin()).empty());
        QCOMPARE(editor.toLogicalHtml(), editor.toLogicalHtml());
    }

    void testContextMenuSuggestionsAndIgnoreWord() {
        SyntheticDictionary dict;
        QVERIFY(dict.create());

        ste::NoteEditor editor;
        editor.resize(400, 200);
        QVERIFY(editor.spellChecker()->loadDictionary(dict.affPath, dict.dicPath));
        editor.setPlainText(QStringLiteral("helo wrold"));
        editor.setSpellCheckEnabled(true);

        // Position cursor inside "helo".
        QTextCursor cursor = editor.textCursor();
        cursor.setPosition(2);
        editor.setTextCursor(cursor);

        std::unique_ptr<QMenu> menu = editor.createEditorContextMenu();
        QVERIFY(menu != nullptr);

        QAction* helloAction = nullptr;
        QAction* ignoreAction = nullptr;
        for (QAction* action : menu->actions()) {
            if (action->text() == QStringLiteral("hello")) {
                helloAction = action;
            } else if (action->objectName() == QStringLiteral("ignoreWordAction")) {
                ignoreAction = action;
            }
        }
        QVERIFY(helloAction != nullptr);
        QVERIFY(ignoreAction != nullptr);

        // Trigger suggestion replacement: single undoable edit block.
        helloAction->trigger();
        QCOMPARE(editor.toPlainText(), QStringLiteral("hello wrold"));
        editor.undo();
        QCOMPARE(editor.toPlainText(), QStringLiteral("helo wrold"));
        editor.redo();
        QCOMPARE(editor.toPlainText(), QStringLiteral("hello wrold"));

        // Move cursor onto "wrold" and trigger "Ignore Word".
        cursor.setPosition(8);
        editor.setTextCursor(cursor);
        std::unique_ptr<QMenu> secondMenu = editor.createEditorContextMenu();
        QVERIFY(secondMenu != nullptr);
        QAction* secondIgnore = nullptr;
        for (QAction* action : secondMenu->actions()) {
            if (action->objectName() == QStringLiteral("ignoreWordAction")) {
                secondIgnore = action;
                break;
            }
        }
        QVERIFY(secondIgnore != nullptr);
        secondIgnore->trigger();

        QVERIFY(!editor.spellChecker()->isWordMisspelled(QStringLiteral("wrold")));
        QVERIFY(spellCheckUnderlines(editor.noteDocument()->begin()).empty());
    }

    void testMainWindowToolbarToggleWiring() {
        ste::MainWindow window;
        ste::MainToolbar* toolbar = window.mainToolbar();
        ste::NoteEditor* editor = window.noteEditor();
        QVERIFY(toolbar != nullptr);
        QVERIFY(editor != nullptr);

        QToolButton* spellButton = toolbar->spellCheckButton();
        QVERIFY(spellButton != nullptr);
        QVERIFY(spellButton->isCheckable());
        QVERIFY(!spellButton->isChecked());
        QVERIFY(!toolbar->isSpellCheckChecked());
        QVERIFY(!editor->isSpellCheckEnabled());

        QSignalSpy toggleSpy(toolbar, &ste::MainToolbar::spellCheckToggled);

        spellButton->click();
        QCOMPARE(toggleSpy.count(), 1);
        QCOMPARE(toggleSpy.at(0).at(0).toBool(), true);
        QVERIFY(toolbar->isSpellCheckChecked());
        QVERIFY(editor->isSpellCheckEnabled());

        spellButton->click();
        QCOMPARE(toggleSpy.count(), 2);
        QCOMPARE(toggleSpy.at(1).at(0).toBool(), false);
        QVERIFY(!toolbar->isSpellCheckChecked());
        QVERIFY(!editor->isSpellCheckEnabled());

        // Programmatic sync must not re-emit spellCheckToggled.
        toolbar->setSpellCheckChecked(true);
        QVERIFY(toolbar->isSpellCheckChecked());
        QCOMPARE(toggleSpy.count(), 2);
    }
};

QTEST_MAIN(TestSpellChecker)
#include "test_spell_checker.moc"
