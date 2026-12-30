#include "app/SessionController.h"
#include "models/HeadingIndex.h"
#include "ui/MainWindow.h"
#include "ui/NoteDocument.h"
#include "ui/NoteEditor.h"
#include "ui/SidebarWidget.h"

#include <QColor>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPalette>
#include <QPixmap>
#include <QSignalSpy>
#include <QString>
#include <QTest>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextCursor>
#include <QTextDocument>

namespace {

void appendBlock(QTextDocument& doc, const QString& text, int headingLevel, bool first = false) {
    QTextCursor cursor(&doc);
    cursor.movePosition(QTextCursor::End);
    if (!first) {
        cursor.insertBlock();
    }
    QTextBlockFormat blockFmt;
    blockFmt.setHeadingLevel(headingLevel);
    cursor.setBlockFormat(blockFmt);
    if (!text.isEmpty()) {
        cursor.insertText(text);
    }
}

} // namespace

class TestHeadingIndex : public QObject {
    Q_OBJECT

private slots:
    void extractsHeadingsInOrderAndIgnoresNormalAndBlank();
    void updatesAndClearsEntries();
    void sidebarDebounceCoalescesRebuilds();
    void sidebarImmediateRebuildAndClear();
    void sidebarNullAndDeletedDocumentSafe();
    void sidebarIndentationThemeAndActivation();
    void mainWindowWiresHeadingIndexAndJumpToBlock();
};

void TestHeadingIndex::extractsHeadingsInOrderAndIgnoresNormalAndBlank() {
    QTextDocument doc;
    appendBlock(doc, QStringLiteral("Title"), 1, true);
    appendBlock(doc, QStringLiteral("Normal paragraph"), 0);
    appendBlock(doc, QStringLiteral("  Section A  "), 2);
    appendBlock(doc, QStringLiteral("   \t  "), 3);
    appendBlock(doc, QStringLiteral("Ignored H4"), 4);
    appendBlock(doc, QStringLiteral("Details"), 3);
    appendBlock(doc, QString(), 1);
    appendBlock(doc, QStringLiteral("Section B"), 2);

    ste::HeadingIndex index;
    QVERIFY(index.empty());

    index.rebuildFromDocument(doc);
    QVERIFY(!index.empty());
    const auto& entries = index.entries();
    QCOMPARE(entries.size(), std::size_t{4});

    QCOMPARE(entries[0].blockNumber, 0);
    QCOMPARE(entries[0].level, 1);
    QCOMPARE(entries[0].text, QStringLiteral("Title"));

    QCOMPARE(entries[1].blockNumber, 2);
    QCOMPARE(entries[1].level, 2);
    QCOMPARE(entries[1].text, QStringLiteral("Section A"));

    QCOMPARE(entries[2].blockNumber, 5);
    QCOMPARE(entries[2].level, 3);
    QCOMPARE(entries[2].text, QStringLiteral("Details"));

    QCOMPARE(entries[3].blockNumber, 7);
    QCOMPARE(entries[3].level, 2);
    QCOMPARE(entries[3].text, QStringLiteral("Section B"));
}

void TestHeadingIndex::updatesAndClearsEntries() {
    QTextDocument doc;
    appendBlock(doc, QStringLiteral("One"), 1, true);
    appendBlock(doc, QStringLiteral("Two"), 2);

    ste::HeadingIndex index;
    index.rebuildFromDocument(doc);
    QCOMPARE(index.entries().size(), std::size_t{2});

    // Demote first block to Normal and update text of second block.
    QTextCursor cursor(doc.findBlockByNumber(0));
    QTextBlockFormat normalFmt;
    normalFmt.setHeadingLevel(0);
    cursor.setBlockFormat(normalFmt);

    index.rebuildFromDocument(doc);
    QCOMPARE(index.entries().size(), std::size_t{1});
    QCOMPARE(index.entries()[0].blockNumber, 1);
    QCOMPARE(index.entries()[0].text, QStringLiteral("Two"));

    index.clear();
    QVERIFY(index.empty());
    QCOMPARE(index.entries().size(), std::size_t{0});
}

void TestHeadingIndex::sidebarDebounceCoalescesRebuilds() {
    ste::SidebarWidget sidebar;
    QTextDocument doc;
    appendBlock(doc, QStringLiteral("First"), 1, true);

    sidebar.scheduleHeadingIndexRebuild(&doc);
    QCOMPARE(sidebar.headingListWidget()->count(), 0);
    QVERIFY(sidebar.headingIndex().empty());

    QTest::qWait(120);
    QCOMPARE(sidebar.headingListWidget()->count(), 0);

    // Mutate and reschedule before 300 ms expires -> timer resets.
    appendBlock(doc, QStringLiteral("Second"), 2);
    sidebar.scheduleHeadingIndexRebuild(&doc);

    QTest::qWait(220);
    QCOMPARE(sidebar.headingListWidget()->count(), 0);

    QTRY_COMPARE_WITH_TIMEOUT(sidebar.headingListWidget()->count(), 2, 600);
    QCOMPARE(sidebar.headingIndex().entries().size(), std::size_t{2});
    QCOMPARE(sidebar.headingListWidget()->item(0)->text(), QStringLiteral("First"));
    QCOMPARE(sidebar.headingListWidget()
                 ->item(0)
                 ->data(ste::SidebarWidget::kHeadingBlockNumberRole)
                 .toInt(),
             0);
    QCOMPARE(
        sidebar.headingListWidget()->item(0)->data(ste::SidebarWidget::kHeadingLevelRole).toInt(),
        1);
    QCOMPARE(sidebar.headingListWidget()->item(1)->text(), QStringLiteral("Second"));
    QCOMPARE(sidebar.headingListWidget()
                 ->item(1)
                 ->data(ste::SidebarWidget::kHeadingBlockNumberRole)
                 .toInt(),
             1);
    QCOMPARE(
        sidebar.headingListWidget()->item(1)->data(ste::SidebarWidget::kHeadingLevelRole).toInt(),
        2);
}

void TestHeadingIndex::sidebarImmediateRebuildAndClear() {
    ste::SidebarWidget sidebar;
    QTextDocument doc;
    appendBlock(doc, QStringLiteral("Immediate"), 1, true);

    sidebar.rebuildHeadingIndexNow(&doc);
    QCOMPARE(sidebar.headingListWidget()->count(), 1);
    QCOMPARE(sidebar.headingListWidget()->item(0)->text(), QStringLiteral("Immediate"));

    // Schedule another rebuild, then clear -> timer must be canceled.
    appendBlock(doc, QStringLiteral("Pending"), 2);
    sidebar.scheduleHeadingIndexRebuild(&doc);
    sidebar.clearHeadingIndex();

    QCOMPARE(sidebar.headingListWidget()->count(), 0);
    QVERIFY(sidebar.headingIndex().empty());

    QTest::qWait(400);
    QCOMPARE(sidebar.headingListWidget()->count(), 0);
    QVERIFY(sidebar.headingIndex().empty());
}

void TestHeadingIndex::sidebarNullAndDeletedDocumentSafe() {
    ste::SidebarWidget sidebar;
    auto* tempDoc = new QTextDocument();
    appendBlock(*tempDoc, QStringLiteral("Transient"), 1, true);

    sidebar.scheduleHeadingIndexRebuild(tempDoc);
    delete tempDoc;

    QTest::qWait(400);
    QCOMPARE(sidebar.headingListWidget()->count(), 0);
    QVERIFY(sidebar.headingIndex().empty());

    sidebar.scheduleHeadingIndexRebuild(nullptr);
    QCOMPARE(sidebar.headingListWidget()->count(), 0);

    sidebar.rebuildHeadingIndexNow(nullptr);
    QCOMPARE(sidebar.headingListWidget()->count(), 0);
}

void TestHeadingIndex::sidebarIndentationThemeAndActivation() {
    ste::SidebarWidget sidebar;
    sidebar.headingIndexContainer()->setVisible(true);
    sidebar.resize(260, 480);
    sidebar.show();

    QTextDocument doc;
    appendBlock(doc, QStringLiteral("Top Heading"), 1, true);
    appendBlock(doc, QStringLiteral("Body"), 0);
    appendBlock(doc, QStringLiteral("Sub Heading"), 2);
    appendBlock(doc, QStringLiteral("Deep Heading"), 3);

    sidebar.rebuildHeadingIndexNow(&doc);

    QListWidget* list = sidebar.headingListWidget();
    QVERIFY(list != nullptr);
    QCOMPARE(list->palette().color(QPalette::Base), QColor(Qt::black));
    QCOMPARE(list->count(), 3);
    QCOMPARE(list->item(0)->data(ste::SidebarWidget::kHeadingLevelRole).toInt(), 1);
    QCOMPARE(list->item(1)->data(ste::SidebarWidget::kHeadingLevelRole).toInt(), 2);
    QCOMPARE(list->item(2)->data(ste::SidebarWidget::kHeadingLevelRole).toInt(), 3);
    QCOMPARE(list->item(0)->text(), QStringLiteral("Top Heading"));
    QCOMPARE(list->item(1)->text(), QStringLiteral("Sub Heading"));
    QCOMPARE(list->item(2)->text(), QStringLiteral("Deep Heading"));

    auto* headerLabel =
        sidebar.headingIndexContainer()->findChild<QLabel*>(QStringLiteral("headingIndexHeader"));
    QVERIFY(headerLabel != nullptr);
    QCOMPARE(headerLabel->text(), QStringLiteral("Node Headings"));

    // Exercise custom delegate paint path offscreen.
    QPixmap snapshot(list->size());
    list->render(&snapshot);
    QVERIFY(!snapshot.isNull());

    QSignalSpy activatedSpy(&sidebar, &ste::SidebarWidget::headingActivated);

    const QRect secondRect = list->visualItemRect(list->item(1));
    QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, secondRect.center());
    QCOMPARE(activatedSpy.count(), 1);
    QCOMPARE(activatedSpy.at(0).at(0).toInt(), 2);

    // Keyboard / activation signal also emits headingActivated.
    emit list->itemActivated(list->item(2));
    QCOMPARE(activatedSpy.count(), 2);
    QCOMPARE(activatedSpy.at(1).at(0).toInt(), 3);
}

void TestHeadingIndex::mainWindowWiresHeadingIndexAndJumpToBlock() {
    ste::MainWindow window;
    window.show();
    auto* sidebar = qobject_cast<ste::SidebarWidget*>(window.sidebarSplitter());
    QVERIFY(sidebar != nullptr);
    ste::NoteEditor* editor = window.noteEditor();
    QVERIFY(editor != nullptr);
    ste::SessionController* session = window.sessionController();
    QVERIFY(session != nullptr);

    // Initially hidden when there are no headings (FR-08).
    QVERIFY(!sidebar->headingIndexContainer()->isVisible());

    session->startSession();
    session->selectNode(1);

    ste::NodeContent content;
    content.nodeId = 1;
    content.html = QStringLiteral("<h1>Intro</h1>"
                                  "<p>Line 1</p>"
                                  "<p>Line 2</p>"
                                  "<h2>Deep Section</h2>"
                                  "<p>Line 3</p>"
                                  "<h3>Conclusion</h3>");
    content.plainText = QStringLiteral("Intro\nLine 1\nLine 2\nDeep Section\nLine 3\nConclusion");
    session->onNodeContentLoaded(1, content, QString{});

    // Automatically shown in the lower half of the sidebar once headings exist (FR-08, FR-17).
    QVERIFY(sidebar->headingIndexContainer()->isVisible());
    QListWidget* list = sidebar->headingListWidget();
    QCOMPARE(list->count(), 3);
    QCOMPARE(list->item(0)->text(), QStringLiteral("Intro"));
    QCOMPARE(list->item(1)->text(), QStringLiteral("Deep Section"));
    QCOMPARE(list->item(2)->text(), QStringLiteral("Conclusion"));

    const int expectedBlock =
        list->item(1)->data(ste::SidebarWidget::kHeadingBlockNumberRole).toInt();
    emit list->itemClicked(list->item(1));
    QCOMPARE(editor->textCursor().blockNumber(), expectedBlock);
    QCOMPARE(editor->textCursor().block().text(), QStringLiteral("Deep Section"));

    // Editing the active document schedules a debounced rebuild.
    appendBlock(*editor->noteDocument(), QStringLiteral("Added Heading"), 2);
    QCOMPARE(list->count(), 3);
    QTRY_COMPARE_WITH_TIMEOUT(list->count(), 4, 800);
    QCOMPARE(list->item(3)->text(), QStringLiteral("Added Heading"));
    QVERIFY(sidebar->headingIndexContainer()->isVisible());

    // Invalidating the active node clears both the editor and heading index and hides container.
    emit sidebar->moveToTrashRequested(1);
    QCOMPARE(list->count(), 0);
    QVERIFY(sidebar->headingIndex().empty());
    QVERIFY(!sidebar->headingIndexContainer()->isVisible());
}

QTEST_MAIN(TestHeadingIndex)
#include "test_heading_index.moc"
