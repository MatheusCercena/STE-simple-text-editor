#include "services/SpellChecker.h"
#include "ui/MainToolbar.h"
#include "ui/MainWindow.h"
#include "ui/NoteDocument.h"
#include "ui/NoteEditor.h"

#include <QAction>
#include <QColor>
#include <QCoreApplication>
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
#include <QWindowStateChangeEvent>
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
        QCOMPARE(checker.idleUnloadIntervalMs(), ste::SpellChecker::kDefaultIdleUnloadMs);
        QCOMPARE(checker.idleUnloadIntervalMs(), 20'000);
        QVERIFY(!checker.isDictionaryLoaded());
        QVERIFY(!checker.isEnabled());
        QVERIFY(checker.document() == nullptr);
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

    void testHighlightBlockEnabledVsDisabledAndUnloadReload() {
        SyntheticDictionary dict;
        QVERIFY(dict.create());

        QTextDocument doc;
        doc.setPlainText(
            QStringLiteral("hello helo https://exmple.org/helo utf8 12345 wrold don't"));

        ste::SpellChecker checker(&doc);
        QVERIFY(checker.loadDictionary(dict.affPath, dict.dicPath));

        // Disabled by default: detached from document, zero underline formats.
        QVERIFY(checker.document() == nullptr);
        QVERIFY(spellCheckUnderlines(doc.begin()).empty());

        // Enable: only "helo" and "wrold" should be underlined; URL, alphanumeric, numbers skipped.
        checker.setEnabled(true);
        QCoreApplication::processEvents();
        QCOMPARE(checker.document(), &doc);
        const auto enabledRanges = spellCheckUnderlines(doc.begin());
        QCOMPARE(enabledRanges.size(), std::size_t{2});
        const QString text = doc.begin().text();
        QCOMPARE(text.mid(enabledRanges[0].first, enabledRanges[0].second), QStringLiteral("helo"));
        QCOMPARE(text.mid(enabledRanges[1].first, enabledRanges[1].second),
                 QStringLiteral("wrold"));
        for (const QTextLayout::FormatRange& range : doc.begin().layout()->formats()) {
            if (range.format.underlineStyle() == QTextCharFormat::SpellCheckUnderline) {
                QCOMPARE(range.format.underlineColor(), QColor(0xFF, 0x2A, 0x2A));
            }
        }

        // Adding a word clears its highlight immediately and invalidates word cache.
        checker.addWord(QStringLiteral("helo"));
        const auto afterAddRanges = spellCheckUnderlines(doc.begin());
        QCOMPARE(afterAddRanges.size(), std::size_t{1});
        QCOMPARE(text.mid(afterAddRanges[0].first, afterAddRanges[0].second),
                 QStringLiteral("wrold"));

        // Disabling clears highlights, detaches document, and unloads Hunspell RAM.
        checker.setEnabled(false);
        QVERIFY(!checker.isDictionaryLoaded());
        QVERIFY(checker.document() == nullptr);
        QVERIFY(spellCheckUnderlines(doc.begin()).empty());
        QCOMPARE(checker.affPath(), dict.affPath);
        QCOMPARE(checker.dicPath(), dict.dicPath);

        // Re-enabling automatically reloads the dictionary asynchronously and preserves session
        // words.
        checker.setEnabled(true);
        QTRY_VERIFY_WITH_TIMEOUT(checker.isDictionaryLoaded(), 1000);
        QCoreApplication::processEvents();
        QCOMPARE(checker.document(), &doc);
        const auto reenabledRanges = spellCheckUnderlines(doc.begin());
        QCOMPARE(reenabledRanges.size(), std::size_t{1});
        QCOMPARE(text.mid(reenabledRanges[0].first, reenabledRanges[0].second),
                 QStringLiteral("wrold"));
    }

    void testIdleAutoUnloadAndLazyReload() {
        SyntheticDictionary dict;
        QVERIFY(dict.create());

        ste::NoteEditor editor;
        editor.setPlainText(QStringLiteral("helo world"));

        ste::SpellChecker* checker = editor.spellChecker();
        QVERIFY(checker != nullptr);
        checker->setIdleUnloadIntervalMs(150);
        QVERIFY(checker->loadDictionary(dict.affPath, dict.dicPath));
        editor.setSpellCheckEnabled(true);
        QCoreApplication::processEvents();

        ste::NoteDocument* doc = editor.noteDocument();
        QVERIFY(doc != nullptr);
        QVERIFY(checker->isDictionaryLoaded());
        QCOMPARE(spellCheckUnderlines(doc->begin()).size(), std::size_t{1});

        // After idle timeout, Hunspell unloads while enabled state and underlines remain intact.
        QTRY_VERIFY_WITH_TIMEOUT(!checker->isDictionaryLoaded(), 1000);
        QVERIFY(checker->isEnabled());
        QCOMPARE(checker->document(), doc);
        QCOMPARE(spellCheckUnderlines(doc->begin()).size(), std::size_t{1});

        // Editing spaces, numbers, punctuation, or already-cached words must NOT trigger a reload.
        QTextCursor cachedEditCursor = editor.textCursor();
        cachedEditCursor.movePosition(QTextCursor::End);
        cachedEditCursor.insertText(QStringLiteral(" 12345 ... world!"));
        QCoreApplication::processEvents();
        QVERIFY(!checker->isDictionaryLoaded());
        QVERIFY(!checker->isAsyncLoadInFlight());
        QCOMPARE(spellCheckUnderlines(doc->begin()).size(), std::size_t{1});

        // Calling suggestions() while idle-unloaded synchronously reloads the dictionary.
        const QStringList sugg = checker->suggestions(QStringLiteral("helo"));
        QVERIFY(checker->isDictionaryLoaded());
        QVERIFY(sugg.contains(QStringLiteral("hello")));

        // Let idle timer unload again, then insert an uncached word to verify async background
        // reload + pending block rehighlight.
        QTRY_VERIFY_WITH_TIMEOUT(!checker->isDictionaryLoaded(), 1000);
        QTextCursor editCursor = editor.textCursor();
        editCursor.movePosition(QTextCursor::End);
        editCursor.insertText(QStringLiteral(" wrold"));
        QTRY_VERIFY_WITH_TIMEOUT(checker->isDictionaryLoaded(), 1000);
        QTRY_COMPARE_WITH_TIMEOUT(spellCheckUnderlines(doc->begin()).size(), std::size_t{2}, 1000);
        const auto ranges = spellCheckUnderlines(doc->begin());
        QCOMPARE(doc->begin().text().mid(ranges[1].first, ranges[1].second),
                 QStringLiteral("wrold"));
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
        QCoreApplication::processEvents();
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
        QCoreApplication::processEvents();
        QVERIFY(editor.isSpellCheckEnabled());
        QVERIFY(editor.spellChecker()->isDictionaryLoaded());
        const auto docBRanges = spellCheckUnderlines(docB.begin());
        QCOMPARE(docBRanges.size(), std::size_t{1});
        QCOMPARE(docB.begin().text().mid(docBRanges[0].first, docBRanges[0].second),
                 QStringLiteral("wrold"));

        editor.setSpellCheckEnabled(false);
        QVERIFY(!editor.isSpellCheckEnabled());
        QVERIFY(!editor.spellChecker()->isDictionaryLoaded());
        QVERIFY(spellCheckUnderlines(docB.begin()).empty());
    }

    void testContextMenuSuggestionsAndIgnoreWord() {
        SyntheticDictionary dict;
        QVERIFY(dict.create());

        ste::NoteEditor editor;
        editor.resize(400, 200);
        QVERIFY(editor.spellChecker()->loadDictionary(dict.affPath, dict.dicPath));
        editor.setPlainText(QStringLiteral("helo wrold"));
        editor.setSpellCheckEnabled(true);
        QCoreApplication::processEvents();

        // Even if idle-unloaded, context menu must lazily reload and show suggestions.
        editor.spellChecker()->unloadDictionary();
        QVERIFY(!editor.spellChecker()->isDictionaryLoaded());

        // Position cursor inside "helo".
        QTextCursor cursor = editor.textCursor();
        cursor.setPosition(2);
        editor.setTextCursor(cursor);

        std::unique_ptr<QMenu> menu = editor.createEditorContextMenu();
        QVERIFY(menu != nullptr);
        QVERIFY(editor.spellChecker()->isDictionaryLoaded());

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
        SyntheticDictionary dict;
        QVERIFY(dict.create());

        ste::MainWindow window;
        ste::MainToolbar* toolbar = window.mainToolbar();
        ste::NoteEditor* editor = window.noteEditor();
        QVERIFY(toolbar != nullptr);
        QVERIFY(editor != nullptr);
        QVERIFY(editor->spellChecker() != nullptr);

        int missingWarnings = 0;
        window.setMissingDictionaryCallback([&missingWarnings]() { ++missingWarnings; });

        QToolButton* spellButton = toolbar->spellCheckButton();
        QVERIFY(spellButton != nullptr);
        QVERIFY(spellButton->isCheckable());
        QVERIFY(!spellButton->isChecked());
        QVERIFY(!toolbar->isSpellCheckChecked());
        QVERIFY(!editor->isSpellCheckEnabled());

        QSignalSpy toggleSpy(toolbar, &ste::MainToolbar::spellCheckToggled);

        // Missing dictionary: toggling off -> on warns every time and keeps spell check disabled.
        editor->spellChecker()->setSystemDictionaryLookupEnabled(false);
        spellButton->click();
        QCOMPARE(missingWarnings, 1);
        QVERIFY(!toolbar->isSpellCheckChecked());
        QVERIFY(!editor->isSpellCheckEnabled());

        spellButton->click();
        QCOMPARE(missingWarnings, 2);
        QVERIFY(!toolbar->isSpellCheckChecked());
        QVERIFY(!editor->isSpellCheckEnabled());

        // With a loaded dictionary: normal toggle on/off flow releases RAM on off and reloads on.
        missingWarnings = 0;
        toggleSpy.clear();
        QVERIFY(editor->spellChecker()->loadDictionary(dict.affPath, dict.dicPath));

        spellButton->click();
        QCOMPARE(toggleSpy.count(), 1);
        QCOMPARE(toggleSpy.at(0).at(0).toBool(), true);
        QCOMPARE(missingWarnings, 0);
        QVERIFY(toolbar->isSpellCheckChecked());
        QVERIFY(editor->isSpellCheckEnabled());
        QVERIFY(editor->spellChecker()->isDictionaryLoaded());

        spellButton->click();
        QCOMPARE(toggleSpy.count(), 2);
        QCOMPARE(toggleSpy.at(1).at(0).toBool(), false);
        QCOMPARE(missingWarnings, 0);
        QVERIFY(!toolbar->isSpellCheckChecked());
        QVERIFY(!editor->isSpellCheckEnabled());
        QVERIFY(!editor->spellChecker()->isDictionaryLoaded());

        // Programmatic sync must not re-emit spellCheckToggled.
        toolbar->setSpellCheckChecked(true);
        QVERIFY(toolbar->isSpellCheckChecked());
        QCOMPARE(toggleSpy.count(), 2);
    }

    void testMinimizeHibernationDebounceAndStateGuard() {
        SyntheticDictionary dict;
        QVERIFY(dict.create());

        ste::MainWindow window;
        ste::NoteEditor* editor = window.noteEditor();
        QVERIFY(editor != nullptr);
        ste::SpellChecker* checker = editor->spellChecker();
        QVERIFY(checker != nullptr);

        checker->setIdleUnloadIntervalMs(0); // Isolate minimize hibernation behavior.
        window.setSpellMinimizeUnloadDelayMs(30);
        QVERIFY(checker->loadDictionary(dict.affPath, dict.dicPath));
        window.mainToolbar()->spellCheckButton()->click();
        QVERIFY(editor->isSpellCheckEnabled());
        QVERIFY(checker->isDictionaryLoaded());

        // Non-minimize transition (Normal -> Maximized) while unloaded must NOT trigger reload.
        checker->unloadDictionary();
        QVERIFY(!checker->isDictionaryLoaded());
        window.setWindowState(Qt::WindowMaximized);
        QWindowStateChangeEvent maxEvent(Qt::WindowNoState);
        QCoreApplication::sendEvent(&window, &maxEvent);
        QVERIFY(!checker->isDictionaryLoaded());

        // Reload and test quick minimize -> restore cancels debounce timer.
        QVERIFY(checker->reloadDictionary());
        window.setWindowState(Qt::WindowMinimized);
        QWindowStateChangeEvent minEvent(Qt::WindowNoState);
        QCoreApplication::sendEvent(&window, &minEvent);
        window.setWindowState(Qt::WindowNoState);
        QWindowStateChangeEvent quickRestoreEvent(Qt::WindowMinimized);
        QCoreApplication::sendEvent(&window, &quickRestoreEvent);
        QTest::qWait(50);
        QVERIFY(checker->isDictionaryLoaded());

        // Sustained minimize unloads after debounce delay, and restore reloads automatically.
        window.setWindowState(Qt::WindowMinimized);
        QWindowStateChangeEvent sustainedMinEvent(Qt::WindowNoState);
        QCoreApplication::sendEvent(&window, &sustainedMinEvent);
        QTRY_VERIFY_WITH_TIMEOUT(!checker->isDictionaryLoaded(), 1000);
        QVERIFY(editor->isSpellCheckEnabled());

        window.setWindowState(Qt::WindowNoState);
        QWindowStateChangeEvent restoreEvent(Qt::WindowMinimized);
        QCoreApplication::sendEvent(&window, &restoreEvent);
        QTRY_VERIFY_WITH_TIMEOUT(checker->isDictionaryLoaded(), 1000);
    }
};

QTEST_MAIN(TestSpellChecker)
#include "test_spell_checker.moc"
