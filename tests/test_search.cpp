#include "app/SessionController.h"
#include "models/NodeTreeModel.h"
#include "persistence/DatabaseWorker.h"
#include "ui/MainToolbar.h"
#include "ui/MainWindow.h"
#include "ui/NoteDocument.h"
#include "ui/NoteEditor.h"
#include "utils/SecureBuffer.h"

#include <QColor>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTextDocument>
#include <QThread>
#include <QToolButton>
#include <QTreeView>
#include <QtTest/QtTest>

#include <cstdlib>
#include <memory>
#include <vector>

namespace ste {

class TestSearch : public QObject {
    Q_OBJECT

private slots:
    void toolbarDebounceScopeAndDynamicVisibility();
    void toolbarArrowKeysAndF3Shortcut();
    void searchShortcutWorksInUltraNarrowWindow();
    void noteEditorHighlightsWrapAroundAndZeroMutation();
    void noteEditorCentersMatchInViewport();
    void mainWindowCurrentNodeSearchAndTitleMatch();
    void mainWindowAllNodesFts5Navigation();
};

void TestSearch::toolbarDebounceScopeAndDynamicVisibility() {
    MainToolbar toolbar;
    toolbar.resize(1600, 36);
    toolbar.show();
    QCoreApplication::processEvents();

    QVERIFY(toolbar.searchLineEdit() != nullptr);
    QVERIFY(toolbar.searchScopeButton() != nullptr);
    QVERIFY(toolbar.searchPreviousButton() != nullptr);
    QVERIFY(toolbar.searchNextButton() != nullptr);
    QVERIFY(toolbar.searchMatchIndexEdit() != nullptr);
    QVERIFY(toolbar.searchMatchTotalLabel() != nullptr);
    QVERIFY(toolbar.searchPreviousButton()->autoRepeat());
    QVERIFY(toolbar.searchNextButton()->autoRepeat());

    QCOMPARE(toolbar.searchScope(), SearchScope::CurrentNode);
    QVERIFY(!toolbar.isSearchNavigationVisible());
    QVERIFY(toolbar.searchPreviousButton()->isHidden());
    QVERIFY(toolbar.searchNextButton()->isHidden());
    QVERIFY(!toolbar.searchMatchIndexEdit()->isVisible());

    QSignalSpy querySpy(&toolbar, &MainToolbar::searchQueryChanged);
    QSignalSpy clearSpy(&toolbar, &MainToolbar::searchCleared);
    QSignalSpy nextSpy(&toolbar, &MainToolbar::searchNextRequested);
    QSignalSpy prevSpy(&toolbar, &MainToolbar::searchPreviousRequested);
    QSignalSpy jumpSpy(&toolbar, &MainToolbar::searchJumpToMatchRequested);

    // Rapid typing should debounce (150-200 ms) into a single query emission.
    toolbar.searchLineEdit()->setText(QStringLiteral("al"));
    QCoreApplication::processEvents();
    QVERIFY(toolbar.isSearchNavigationVisible());
    QVERIFY(!toolbar.searchPreviousButton()->isHidden());
    QVERIFY(!toolbar.searchNextButton()->isHidden());
    QVERIFY(toolbar.searchMatchIndexEdit()->isVisible());
    QCOMPARE(querySpy.count(), 0);

    QTest::qWait(60);
    toolbar.searchLineEdit()->setText(QStringLiteral("alpha"));
    QCOMPARE(querySpy.count(), 0);

    QTRY_COMPARE_WITH_TIMEOUT(querySpy.count(), 1, 500);
    QCOMPARE(querySpy.at(0).at(0).toString(), QStringLiteral("alpha"));
    QCOMPARE(querySpy.at(0).at(1).value<SearchScope>(), SearchScope::CurrentNode);

    // Toggling scope immediately re-emits query with the new scope.
    toolbar.searchScopeButton()->click();
    QCOMPARE(toolbar.searchScope(), SearchScope::AllNodes);
    QCOMPARE(querySpy.count(), 2);
    QCOMPARE(querySpy.at(1).at(0).toString(), QStringLiteral("alpha"));
    QCOMPARE(querySpy.at(1).at(1).value<SearchScope>(), SearchScope::AllNodes);

    // Match status updates editable index + total label and enables nav buttons.
    toolbar.setSearchMatchStatus(1, 5);
    QCOMPARE(toolbar.searchMatchStatusText(), QStringLiteral("2 / 5"));
    QVERIFY(toolbar.searchNextButton()->isEnabled());
    QVERIFY(toolbar.searchPreviousButton()->isEnabled());
    QVERIFY(toolbar.searchMatchIndexEdit()->isEnabled());

    // Editing the index input and pressing Return emits searchJumpToMatchRequested.
    toolbar.searchMatchIndexEdit()->setText(QStringLiteral("4"));
    QTest::keyClick(toolbar.searchMatchIndexEdit(), Qt::Key_Return);
    QCOMPARE(jumpSpy.count(), 1);
    QCOMPARE(jumpSpy.at(0).at(0).toInt(), 3);

    toolbar.searchNextButton()->click();
    toolbar.searchPreviousButton()->click();
    QCOMPARE(nextSpy.count(), 1);
    QCOMPARE(prevSpy.count(), 1);

    // Zero matches disables nav buttons and formats 0 / 0.
    toolbar.setSearchMatchStatus(-1, 0);
    QCOMPARE(toolbar.searchMatchStatusText(), QStringLiteral("0 / 0"));
    QVERIFY(!toolbar.searchNextButton()->isEnabled());
    QVERIFY(!toolbar.searchPreviousButton()->isEnabled());
    QVERIFY(!toolbar.searchMatchIndexEdit()->isEnabled());

    // Clearing hides dynamic nav controls and emits searchCleared.
    toolbar.clearSearch();
    QCoreApplication::processEvents();
    QVERIFY(toolbar.searchQuery().isEmpty());
    QVERIFY(!toolbar.isSearchNavigationVisible());
    QVERIFY(toolbar.searchPreviousButton()->isHidden());
    QVERIFY(toolbar.searchNextButton()->isHidden());
    QVERIFY(!toolbar.searchMatchIndexEdit()->isVisible());
    QCOMPARE(clearSpy.count(), 1);
}

void TestSearch::toolbarArrowKeysAndF3Shortcut() {
    MainWindow window;
    window.resize(1400, 720);
    window.show();
    QCoreApplication::processEvents();

    window.noteEditor()->loadLogicalHtml(
        QStringLiteral("<p>one match, two match, three match</p>"));

    // F3 activates and focuses search even when toolbar was unpinned.
    window.setToolbarPinned(false);
    QVERIFY(!window.isToolbarPinned());
    QTest::keyClick(&window, Qt::Key_F3);
    QCoreApplication::processEvents();
    QVERIFY(window.isToolbarPinned());

    // Enter query and wait for debounce.
    QLineEdit* input = window.mainToolbar()->searchLineEdit();
    input->setText(QStringLiteral("match"));
    QTRY_COMPARE_WITH_TIMEOUT(window.noteEditor()->searchMatchCount(), 3, 500);
    QCOMPARE(window.noteEditor()->currentSearchMatchIndex(), 0);

    // Down and Right arrows advance matches.
    QTest::keyClick(input, Qt::Key_Down);
    QCOMPARE(window.noteEditor()->currentSearchMatchIndex(), 1);
    QTest::keyClick(input, Qt::Key_Right);
    QCOMPARE(window.noteEditor()->currentSearchMatchIndex(), 2);

    // Up and Left arrows go back.
    QTest::keyClick(input, Qt::Key_Up);
    QCOMPARE(window.noteEditor()->currentSearchMatchIndex(), 1);
    QTest::keyClick(input, Qt::Key_Left);
    QCOMPARE(window.noteEditor()->currentSearchMatchIndex(), 0);

    // Enter still advances.
    QTest::keyClick(input, Qt::Key_Return);
    QCOMPARE(window.noteEditor()->currentSearchMatchIndex(), 1);
}

void TestSearch::searchShortcutWorksInUltraNarrowWindow() {
    MainWindow window;
    window.resize(360, 480);
    window.show();
    QCoreApplication::processEvents();

    window.noteEditor()->loadLogicalHtml(QStringLiteral("<p>needle one, needle two</p>"));

    // Even when the window is far too narrow for two full rows, Ctrl+F reveals and focuses search.
    QTest::keyClick(&window, Qt::Key_F, Qt::ControlModifier);
    QCoreApplication::processEvents();

    QLineEdit* input = window.mainToolbar()->searchLineEdit();
    QVERIFY(input != nullptr);
    QVERIFY(input->isVisible());

    input->setText(QStringLiteral("needle"));
    QTRY_COMPARE_WITH_TIMEOUT(window.noteEditor()->searchMatchCount(), 2, 500);
    QCOMPARE(window.noteEditor()->currentSearchMatchIndex(), 0);

    // Shift+F3 navigates backward even when toolbar is unpinned/hidden.
    window.setToolbarPinned(false);
    QCoreApplication::processEvents();
    QVERIFY(!window.mainToolbar()->isVisible());

    QTest::keyClick(&window, Qt::Key_F3, Qt::ShiftModifier);
    QCOMPARE(window.noteEditor()->currentSearchMatchIndex(), 1);
}

void TestSearch::noteEditorHighlightsWrapAroundAndZeroMutation() {
    NoteEditor editor;
    editor.loadLogicalHtml(
        QStringLiteral("<p>Alpha beta ALPHA gamma alpha.</p><p>Second paragraph.</p>"));
    editor.document()->setModified(false);

    const QString htmlBefore = editor.toLogicalHtml();
    const int undoBefore = editor.document()->availableUndoSteps();
    const int redoBefore = editor.document()->availableRedoSteps();

    const int matchCount = editor.setSearchQuery(QStringLiteral("alpha"));
    QCOMPARE(matchCount, 3);
    QCOMPARE(editor.searchMatchCount(), 3);
    QCOMPARE(editor.currentSearchMatchIndex(), 0);
    QCOMPARE(editor.extraSelections().size(), 3);

    // Active match (index 0) must have distinct background from inactive matches.
    const QColor activeBg = editor.extraSelections().at(0).format.background().color();
    const QColor inactiveBg = editor.extraSelections().at(1).format.background().color();
    QVERIFY(activeBg != inactiveBg);

    // Navigate forward with wrap-around.
    QVERIFY(editor.nextSearchMatch());
    QCOMPARE(editor.currentSearchMatchIndex(), 1);
    QCOMPARE(editor.extraSelections().at(1).format.background().color(), activeBg);
    QCOMPARE(editor.extraSelections().at(0).format.background().color(), inactiveBg);

    QVERIFY(editor.nextSearchMatch());
    QCOMPARE(editor.currentSearchMatchIndex(), 2);

    QVERIFY(editor.nextSearchMatch());
    QCOMPARE(editor.currentSearchMatchIndex(), 0);

    // Navigate backward with wrap-around.
    QVERIFY(editor.previousSearchMatch());
    QCOMPARE(editor.currentSearchMatchIndex(), 2);

    // Document HTML, modified flag, and undo/redo history must remain untouched.
    QCOMPARE(editor.toLogicalHtml(), htmlBefore);
    QVERIFY(!editor.document()->isModified());
    QCOMPARE(editor.document()->availableUndoSteps(), undoBefore);
    QCOMPARE(editor.document()->availableRedoSteps(), redoBefore);

    // Clearing highlights removes extra selections.
    editor.clearSearchHighlights();
    QCOMPARE(editor.searchMatchCount(), 0);
    QCOMPARE(editor.currentSearchMatchIndex(), -1);
    QVERIFY(editor.extraSelections().isEmpty());
    QVERIFY(!editor.nextSearchMatch());
    QVERIFY(!editor.previousSearchMatch());
}

void TestSearch::noteEditorCentersMatchInViewport() {
    NoteEditor editor;
    editor.resize(600, 240);
    editor.show();
    QCoreApplication::processEvents();

    QString html;
    for (int i = 0; i < 60; ++i) {
        if (i == 30) {
            html += QStringLiteral("<p>Line 30 has TARGET_TOKEN right here.</p>");
        } else {
            html += QStringLiteral("<p>Filler paragraph line %1 for scrolling.</p>").arg(i);
        }
    }
    editor.loadLogicalHtml(html);
    QCoreApplication::processEvents();
    editor.verticalScrollBar()->setValue(0);

    QCOMPARE(editor.setSearchQuery(QStringLiteral("TARGET_TOKEN")), 1);
    QCoreApplication::processEvents();

    const QRect rect = editor.cursorRect();
    const int viewportCenterY = editor.viewport()->height() / 2;
    QVERIFY2(std::abs(rect.center().y() - viewportCenterY) <= 30,
             qPrintable(QStringLiteral("Expected match near viewport center %1, got %2")
                            .arg(viewportCenterY)
                            .arg(rect.center().y())));
}

void TestSearch::mainWindowCurrentNodeSearchAndTitleMatch() {
    MainWindow window;
    window.show();

    window.noteEditor()->loadLogicalHtml(
        QStringLiteral("<p>Encrypted notes keep secrets safe. Keep backups too.</p>"));

    window.mainToolbar()->searchLineEdit()->setText(QStringLiteral("keep"));
    QTRY_COMPARE_WITH_TIMEOUT(window.noteEditor()->searchMatchCount(), 2, 500);
    QCOMPARE(window.noteEditor()->currentSearchMatchIndex(), 0);
    QCOMPARE(window.mainToolbar()->searchMatchStatusText(), QStringLiteral("1 / 2"));

    window.mainToolbar()->searchNextButton()->click();
    QCOMPARE(window.noteEditor()->currentSearchMatchIndex(), 1);
    QCOMPARE(window.mainToolbar()->searchMatchStatusText(), QStringLiteral("2 / 2"));

    window.mainToolbar()->searchPreviousButton()->click();
    QCOMPARE(window.noteEditor()->currentSearchMatchIndex(), 0);
    QCOMPARE(window.mainToolbar()->searchMatchStatusText(), QStringLiteral("1 / 2"));

    // Clicking / placing cursor inside the 2nd highlighted match focuses it and updates the
    // counter.
    const int secondMatchPos = static_cast<int>(
        window.noteEditor()->toPlainText().indexOf(QStringLiteral("Keep"), 0, Qt::CaseSensitive));
    QVERIFY(secondMatchPos > 0);
    QTextCursor clickCursor(window.noteEditor()->document());
    clickCursor.setPosition(secondMatchPos + 1);
    window.noteEditor()->setTextCursor(clickCursor);
    QCOMPARE(window.noteEditor()->currentSearchMatchIndex(), 1);
    QCOMPARE(window.mainToolbar()->searchMatchStatusText(), QStringLiteral("2 / 2"));

    // Typing "1" in the index editor jumps straight back to the first match.
    window.mainToolbar()->searchMatchIndexEdit()->setText(QStringLiteral("1"));
    QTest::keyClick(window.mainToolbar()->searchMatchIndexEdit(), Qt::Key_Return);
    QCOMPARE(window.noteEditor()->currentSearchMatchIndex(), 0);
    QCOMPARE(window.mainToolbar()->searchMatchStatusText(), QStringLiteral("1 / 2"));

    window.mainToolbar()->clearSearch();
    QCoreApplication::processEvents();
    QCOMPARE(window.noteEditor()->searchMatchCount(), 0);
    QVERIFY(window.noteEditor()->extraSelections().isEmpty());
    QVERIFY(!window.mainToolbar()->isSearchNavigationVisible());
    QVERIFY(window.mainToolbar()->searchNextButton()->isHidden());
}

void TestSearch::mainWindowAllNodesFts5Navigation() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString dbPath = tempDir.filePath(QStringLiteral("search_test.db"));

    QThread workerThread;
    auto* worker = new DatabaseWorker();
    worker->moveToThread(&workerThread);
    QObject::connect(&workerThread, &QThread::finished, worker, &QObject::deleteLater);
    workerThread.start();

    struct ThreadGuard {
        QThread* thread = nullptr;
        DatabaseWorker* dbWorker = nullptr;
        ~ThreadGuard() {
            if (dbWorker != nullptr && thread != nullptr && thread->isRunning()) {
                QMetaObject::invokeMethod(
                    dbWorker, [w = dbWorker]() { w->closeDatabase(false, 0, QString{}); },
                    Qt::BlockingQueuedConnection);
            }
            if (thread != nullptr && thread->isRunning()) {
                thread->quit();
                thread->wait(5000);
            }
        }
    } threadGuard{&workerThread, worker};

    QSignalSpy openSpy(worker, &DatabaseWorker::databaseOpened);
    auto passphrase = std::make_shared<SecureBuffer>();
    passphrase->assign("test-passphrase-123");
    QMetaObject::invokeMethod(
        worker, [worker, dbPath, passphrase]() { worker->openDatabase(dbPath, passphrase, 30); },
        Qt::QueuedConnection);
    QTRY_COMPARE_WITH_TIMEOUT(openSpy.count(), 1, 5000);
    QVERIFY(openSpy.at(0).at(0).toBool());

    // Create and populate three nodes in the encrypted database before binding MainWindow
    // so SessionController/MainWindow load the persisted FTS5-indexed content cleanly.
    QSignalSpy treeSpy(worker, &DatabaseWorker::treeNodesUpdated);
    QMetaObject::invokeMethod(
        worker, [worker]() { worker->createNode(std::nullopt, 0, QStringLiteral("Alpha Note")); },
        Qt::QueuedConnection);
    QTRY_COMPARE_WITH_TIMEOUT(treeSpy.count(), 1, 5000);
    const auto nodesAfter1 = treeSpy.at(0).at(0).value<std::vector<NodeMeta>>();
    QCOMPARE(nodesAfter1.size(), std::size_t{1});
    const NodeId node1Id = nodesAfter1[0].id;

    QMetaObject::invokeMethod(
        worker, [worker]() { worker->createNode(std::nullopt, 1, QStringLiteral("Beta Note")); },
        Qt::QueuedConnection);
    QTRY_COMPARE_WITH_TIMEOUT(treeSpy.count(), 2, 5000);
    const auto nodesAfter2 = treeSpy.at(1).at(0).value<std::vector<NodeMeta>>();
    QCOMPARE(nodesAfter2.size(), std::size_t{2});
    const NodeId node2Id = nodesAfter2[1].id;

    QMetaObject::invokeMethod(
        worker, [worker]() { worker->createNode(std::nullopt, 2, QStringLiteral("Gamma Note")); },
        Qt::QueuedConnection);
    QTRY_COMPARE_WITH_TIMEOUT(treeSpy.count(), 3, 5000);
    const auto nodesAfter3 = treeSpy.at(2).at(0).value<std::vector<NodeMeta>>();
    QCOMPARE(nodesAfter3.size(), std::size_t{3});
    const NodeId node3Id = nodesAfter3[2].id;

    // Populate content for all three nodes (node1 and node3 match "obsidian", node2 does not).
    QSignalSpy savedSpy(worker, &DatabaseWorker::nodeSaved);
    QMetaObject::invokeMethod(
        worker,
        [worker, node1Id, node2Id, node3Id]() {
            worker->saveNodeContent(
                node1Id, QStringLiteral("<p>First obsidian rock and second obsidian shard.</p>"),
                QStringLiteral("First obsidian rock and second obsidian shard."), {});
            worker->saveNodeContent(node2Id, QStringLiteral("<p>Unrelated granite text.</p>"),
                                    QStringLiteral("Unrelated granite text."), {});
            worker->saveNodeContent(node3Id, QStringLiteral("<p>Another obsidian discovery.</p>"),
                                    QStringLiteral("Another obsidian discovery."), {});
        },
        Qt::QueuedConnection);
    QTRY_COMPARE_WITH_TIMEOUT(savedSpy.count(), 3, 5000);

    MainWindow window;
    window.resize(1400, 720);
    window.bindDatabaseWorker(worker);
    window.nodeTreeModel()->resetFromMetadata(nodesAfter3);
    window.show();

    // Start on node2 (non-matching).
    QCOMPARE(window.nodeTreeModel()->rowCount(), 3);
    const QModelIndex idx2 = window.nodeTreeModel()->indexForNodeId(node2Id);
    QVERIFY(idx2.isValid());
    window.sidebarTreeView()->setCurrentIndex(idx2);
    QTRY_VERIFY_WITH_TIMEOUT(
        window.sessionController()->activeNodeId() == node2Id &&
            window.noteEditor()->toPlainText().contains(QStringLiteral("granite")),
        5000);

    // Switch toolbar search to All Nodes and search for "obsidian".
    window.mainToolbar()->setSearchScope(SearchScope::AllNodes);
    QCOMPARE(window.mainToolbar()->searchScope(), SearchScope::AllNodes);
    window.mainToolbar()->searchLineEdit()->setText(QStringLiteral("obsidian"));

    // Should jump asynchronously via FTS5 to the first matching node and highlight its matches.
    QTRY_VERIFY_WITH_TIMEOUT(window.sessionController()->activeNodeId().has_value() &&
                                 (*window.sessionController()->activeNodeId() == node1Id ||
                                  *window.sessionController()->activeNodeId() == node3Id) &&
                                 window.noteEditor()->searchMatchCount() > 0,
                             5000);

    const NodeId firstHitNodeId = *window.sessionController()->activeNodeId();
    const NodeId secondHitNodeId = (firstHitNodeId == node1Id) ? node3Id : node1Id;
    // Total occurrences across all matching nodes = 2 (node1) + 1 (node3) = 3.
    QCOMPARE(window.mainToolbar()->searchMatchStatusText(), QStringLiteral("1 / 3"));

    // If first hit is node1 (2 matches), first Next advances within node1 (2 / 3), then second
    // Next jumps to node3 (3 / 3).
    const int firstNodeMatches = window.noteEditor()->searchMatchCount();
    for (int i = 1; i < firstNodeMatches; ++i) {
        window.mainToolbar()->searchNextButton()->click();
        QCOMPARE(window.noteEditor()->currentSearchMatchIndex(), i);
        QCOMPARE(*window.sessionController()->activeNodeId(), firstHitNodeId);
        QCOMPARE(window.mainToolbar()->searchMatchStatusText(),
                 QStringLiteral("%1 / 3").arg(i + 1));
    }

    // Next click should cross into the second matching node and highlight matches after load.
    const QString expectedSecondText = (secondHitNodeId == node1Id)
                                           ? QStringLiteral("obsidian rock")
                                           : QStringLiteral("obsidian discovery");
    const QString expectedFirstText = (firstHitNodeId == node1Id)
                                          ? QStringLiteral("obsidian rock")
                                          : QStringLiteral("obsidian discovery");

    window.mainToolbar()->searchNextButton()->click();
    QTRY_VERIFY_WITH_TIMEOUT(window.sessionController()->activeNodeId() == secondHitNodeId &&
                                 window.noteEditor()->toPlainText().contains(expectedSecondText) &&
                                 window.noteEditor()->searchMatchCount() > 0,
                             5000);
    QCOMPARE(window.mainToolbar()->searchMatchStatusText(),
             QStringLiteral("%1 / 3").arg(firstNodeMatches + 1));
    QCOMPARE(window.noteEditor()->currentSearchMatchIndex(), 0);

    // Previous click should jump back to the first matching node (landing on its last match).
    window.mainToolbar()->searchPreviousButton()->click();
    QTRY_VERIFY_WITH_TIMEOUT(window.sessionController()->activeNodeId() == firstHitNodeId &&
                                 window.noteEditor()->toPlainText().contains(expectedFirstText) &&
                                 window.noteEditor()->searchMatchCount() == firstNodeMatches,
                             5000);
    QCOMPARE(window.mainToolbar()->searchMatchStatusText(),
             QStringLiteral("%1 / 3").arg(firstNodeMatches));
    QCOMPARE(window.noteEditor()->currentSearchMatchIndex(), firstNodeMatches - 1);

    // Typing the index of the second node's match directly into the counter jumps across nodes.
    window.mainToolbar()->searchMatchIndexEdit()->setText(QString::number(firstNodeMatches + 1));
    QTest::keyClick(window.mainToolbar()->searchMatchIndexEdit(), Qt::Key_Return);
    QTRY_VERIFY_WITH_TIMEOUT(window.sessionController()->activeNodeId() == secondHitNodeId &&
                                 window.noteEditor()->toPlainText().contains(expectedSecondText) &&
                                 window.noteEditor()->searchMatchCount() > 0,
                             5000);
    QCOMPARE(window.mainToolbar()->searchMatchStatusText(),
             QStringLiteral("%1 / 3").arg(firstNodeMatches + 1));

    // Clearing search resets highlights and hides nav buttons.
    window.mainToolbar()->clearSearch();
    QCoreApplication::processEvents();
    QCOMPARE(window.noteEditor()->searchMatchCount(), 0);
    QVERIFY(window.noteEditor()->extraSelections().isEmpty());
    QVERIFY(!window.mainToolbar()->isSearchNavigationVisible());
    QVERIFY(window.mainToolbar()->searchNextButton()->isHidden());
    QVERIFY(window.mainToolbar()->searchPreviousButton()->isHidden());

    window.bindDatabaseWorker(nullptr);
}

} // namespace ste

QTEST_MAIN(ste::TestSearch)
#include "test_search.moc"
