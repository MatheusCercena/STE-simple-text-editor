#include "models/NodeTreeModel.h"
#include "persistence/DatabaseWorker.h"
#include "ui/MainWindow.h"
#include "ui/TrashDialog.h"
#include "utils/SecureBuffer.h"

#include <QAbstractItemView>
#include <QAction>
#include <QColor>
#include <QImage>
#include <QLineEdit>
#include <QMenu>
#include <QMetaObject>
#include <QPalette>
#include <QPushButton>
#include <QSignalSpy>
#include <QSplitter>
#include <QTemporaryDir>
#include <QThread>
#include <QTreeView>
#include <QTreeWidget>
#include <QtTest>

#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace {

std::shared_ptr<ste::SecureBuffer> makePassphrase(std::string_view text) {
    auto buf = std::make_shared<ste::SecureBuffer>(text.size());
    buf->assign(text);
    return buf;
}

ste::NodeMeta makeNode(ste::NodeId id, std::optional<ste::NodeId> parentId, int sortOrder,
                       const QString& title) {
    ste::NodeMeta meta;
    meta.id = id;
    meta.parentId = parentId;
    meta.sortOrder = sortOrder;
    meta.title = title;
    return meta;
}

QAction* findAction(QMenu* menu, const QString& objectName) {
    for (QAction* action : menu->actions()) {
        if (action->objectName() == objectName) {
            return action;
        }
    }
    return nullptr;
}

} // namespace

class TestSidebarTree : public QObject {
    Q_OBJECT

private slots:
    void mountsSidebarTreeViewWithDarkTheme();
    void displaysPopulatedHierarchy();
    void dragDropAndExpandCollapseAll();
    void contextMenuActionStatesAndSignals();
    void emptySidebarContextMenuAddsRootNode();
    void f2TriggersInlineRename();
    void doubleClickExpandsCollapsedAndRenamesExpandedOrLeaf();
    void deleteConfirmationsSingleAndDouble();
    void preservesExpandedBranchesAcrossMutations();
    void contextMenuCopyCutPasteAndCycleProtection();
    void hidesGuideLinesForParentsAndKeepsLeafGuides();
    void endToEndWorkerPersistenceAndTrashRoundTrip();
};

void TestSidebarTree::mountsSidebarTreeViewWithDarkTheme() {
    ste::MainWindow window;

    QCOMPARE(window.palette().color(QPalette::Window), QColor(Qt::black));
    QCOMPARE(window.palette().color(QPalette::Base), QColor(Qt::black));
    QVERIFY(!window.isAnimated());

    auto* splitter = qobject_cast<QSplitter*>(window.centralWidget());
    QVERIFY(splitter != nullptr);
    QCOMPARE(splitter->orientation(), Qt::Horizontal);
    QCOMPARE(splitter->count(), 2);

    QTreeView* treeView = window.sidebarTreeView();
    ste::NodeTreeModel* model = window.nodeTreeModel();
    QSplitter* sidebarSplitter = window.sidebarSplitter();
    QVERIFY(treeView != nullptr);
    QVERIFY(model != nullptr);
    QVERIFY(sidebarSplitter != nullptr);
    QCOMPARE(splitter->widget(0), sidebarSplitter);
    QCOMPARE(sidebarSplitter->widget(0), treeView);
    QCOMPARE(treeView->model(), model);
    QVERIFY(treeView->isHeaderHidden());
    QVERIFY(!treeView->isAnimated());
    QCOMPARE(treeView->selectionMode(), QAbstractItemView::SingleSelection);
    QVERIFY(treeView->dragEnabled());
    QVERIFY(treeView->acceptDrops());
    QVERIFY(treeView->showDropIndicator());
    QCOMPARE(treeView->dragDropMode(), QAbstractItemView::InternalMove);
    QCOMPARE(treeView->defaultDropAction(), Qt::MoveAction);
}

void TestSidebarTree::displaysPopulatedHierarchy() {
    ste::MainWindow window;

    window.nodeTreeModel()->resetFromMetadata({
        makeNode(1, std::nullopt, 0, QStringLiteral("Work")),
        makeNode(2, 1, 0, QStringLiteral("Specs")),
        makeNode(3, std::nullopt, 1, QStringLiteral("Personal")),
    });
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    QTreeView* treeView = window.sidebarTreeView();
    const QModelIndex rootAIdx = window.nodeTreeModel()->indexForNodeId(1);
    const QModelIndex childA1Idx = window.nodeTreeModel()->indexForNodeId(2);
    const QModelIndex rootBIdx = window.nodeTreeModel()->indexForNodeId(3);

    QVERIFY(rootAIdx.isValid());
    QVERIFY(childA1Idx.isValid());
    QVERIFY(rootBIdx.isValid());

    treeView->expand(rootAIdx);
    QVERIFY(treeView->isExpanded(rootAIdx));
    QCOMPARE(treeView->model()->rowCount(), 2);
    QCOMPARE(treeView->model()->rowCount(rootAIdx), 1);
    QCOMPARE(treeView->model()->data(childA1Idx, Qt::DisplayRole).toString(),
             QStringLiteral("Specs"));
}

void TestSidebarTree::dragDropAndExpandCollapseAll() {
    ste::MainWindow window;
    window.nodeTreeModel()->resetFromMetadata({
        makeNode(1, std::nullopt, 0, QStringLiteral("Root A")),
        makeNode(2, 1, 0, QStringLiteral("Child A1")),
        makeNode(3, 2, 0, QStringLiteral("Grandchild A1a")),
        makeNode(4, std::nullopt, 1, QStringLiteral("Root B")),
    });

    QTreeView* treeView = window.sidebarTreeView();
    const QModelIndex rootAIdx = window.nodeTreeModel()->indexForNodeId(1);
    const QModelIndex childA1Idx = window.nodeTreeModel()->indexForNodeId(2);

    window.expandAllNodes();
    QVERIFY(treeView->isExpanded(rootAIdx));
    QVERIFY(treeView->isExpanded(childA1Idx));

    window.collapseAllNodes();
    QVERIFY(!treeView->isExpanded(rootAIdx));
    QVERIFY(!treeView->isExpanded(childA1Idx));
}

void TestSidebarTree::contextMenuActionStatesAndSignals() {
    ste::MainWindow window;
    window.nodeTreeModel()->resetFromMetadata({
        makeNode(1, std::nullopt, 0, QStringLiteral("Root First")),
        makeNode(2, std::nullopt, 1, QStringLiteral("Root Second")),
        makeNode(3, 1, 0, QStringLiteral("Child First")),
        makeNode(4, 1, 1, QStringLiteral("Child Second")),
    });

    // Root first sibling: cannot move up (root) and cannot move down (no preceding sibling).
    {
        auto menu = window.createSidebarContextMenu(window.nodeTreeModel()->indexForNodeId(1));
        QVERIFY(menu != nullptr);
        QVERIFY(findAction(menu.get(), QStringLiteral("addSiblingAction")) != nullptr);
        QVERIFY(findAction(menu.get(), QStringLiteral("addChildAction")) != nullptr);
        QVERIFY(findAction(menu.get(), QStringLiteral("renameNodeAction")) != nullptr);
        QVERIFY(findAction(menu.get(), QStringLiteral("duplicateNodeAction")) != nullptr);
        QVERIFY(findAction(menu.get(), QStringLiteral("moveToTrashAction")) != nullptr);
        QVERIFY(findAction(menu.get(), QStringLiteral("deletePermanentlyAction")) != nullptr);

        QAction* up = findAction(menu.get(), QStringLiteral("moveLevelUpAction"));
        QAction* down = findAction(menu.get(), QStringLiteral("moveLevelDownAction"));
        QVERIFY(up != nullptr && !up->isEnabled());
        QVERIFY(down != nullptr && !down->isEnabled());
    }

    // Root second sibling: cannot move up (root), CAN move down (into Root First).
    {
        auto menu = window.createSidebarContextMenu(window.nodeTreeModel()->indexForNodeId(2));
        QAction* up = findAction(menu.get(), QStringLiteral("moveLevelUpAction"));
        QAction* down = findAction(menu.get(), QStringLiteral("moveLevelDownAction"));
        QVERIFY(!up->isEnabled());
        QVERIFY(down->isEnabled());

        QSignalSpy moveSpy(&window, &ste::MainWindow::moveNodeRequested);
        down->trigger();
        QCOMPARE(moveSpy.count(), 1);
        QCOMPARE(moveSpy.at(0).at(0).value<ste::NodeId>(), ste::NodeId{2});
        QCOMPARE(moveSpy.at(0).at(1).value<std::optional<ste::NodeId>>(),
                 std::optional<ste::NodeId>{1});
        QCOMPARE(moveSpy.at(0).at(2).toInt(), 2);
    }

    // First child: CAN move up, cannot move down.
    {
        auto menu = window.createSidebarContextMenu(window.nodeTreeModel()->indexForNodeId(3));
        QAction* up = findAction(menu.get(), QStringLiteral("moveLevelUpAction"));
        QAction* down = findAction(menu.get(), QStringLiteral("moveLevelDownAction"));
        QVERIFY(up->isEnabled());
        QVERIFY(!down->isEnabled());

        QSignalSpy moveSpy(&window, &ste::MainWindow::moveNodeRequested);
        up->trigger();
        QCOMPARE(moveSpy.count(), 1);
        QCOMPARE(moveSpy.at(0).at(0).value<ste::NodeId>(), ste::NodeId{3});
        QVERIFY(!moveSpy.at(0).at(1).value<std::optional<ste::NodeId>>().has_value());
        QCOMPARE(moveSpy.at(0).at(2).toInt(), 1);
    }

    // Second child: CAN move up and CAN move down; also verify sibling/child/duplicate signals.
    {
        auto menu = window.createSidebarContextMenu(window.nodeTreeModel()->indexForNodeId(4));
        QVERIFY(findAction(menu.get(), QStringLiteral("moveLevelUpAction"))->isEnabled());
        QVERIFY(findAction(menu.get(), QStringLiteral("moveLevelDownAction"))->isEnabled());

        QSignalSpy addSiblingSpy(&window, &ste::MainWindow::addSiblingRequested);
        QSignalSpy addChildSpy(&window, &ste::MainWindow::addChildRequested);
        QSignalSpy duplicateSpy(&window, &ste::MainWindow::duplicateNodeRequested);

        findAction(menu.get(), QStringLiteral("addSiblingAction"))->trigger();
        findAction(menu.get(), QStringLiteral("addChildAction"))->trigger();
        findAction(menu.get(), QStringLiteral("duplicateNodeAction"))->trigger();

        QCOMPARE(addSiblingSpy.count(), 1);
        QCOMPARE(addSiblingSpy.at(0).at(0).value<ste::NodeId>(), ste::NodeId{4});
        QCOMPARE(addChildSpy.count(), 1);
        QCOMPARE(addChildSpy.at(0).at(0).value<ste::NodeId>(), ste::NodeId{4});
        QCOMPARE(duplicateSpy.count(), 1);
        QCOMPARE(duplicateSpy.at(0).at(0).value<ste::NodeId>(), ste::NodeId{4});
    }
}

void TestSidebarTree::emptySidebarContextMenuAddsRootNode() {
    ste::MainWindow window;

    // Empty-area context menu (also used when the sidebar has no nodes yet).
    {
        auto menu = window.createSidebarContextMenu(QModelIndex{});
        QVERIFY(menu != nullptr);
        QAction* addRootAction = findAction(menu.get(), QStringLiteral("addRootNodeAction"));
        QVERIFY(addRootAction != nullptr);
        QVERIFY(findAction(menu.get(), QStringLiteral("addChildAction")) == nullptr);
        QVERIFY(findAction(menu.get(), QStringLiteral("renameNodeAction")) == nullptr);
        QVERIFY(findAction(menu.get(), QStringLiteral("moveToTrashAction")) == nullptr);
        QVERIFY(findAction(menu.get(), QStringLiteral("deletePermanentlyAction")) == nullptr);

        QSignalSpy addSiblingSpy(&window, &ste::MainWindow::addSiblingRequested);
        addRootAction->trigger();
        QCOMPARE(addSiblingSpy.count(), 1);
        QCOMPARE(addSiblingSpy.at(0).at(0).value<ste::NodeId>(), ste::NodeId{0});
    }

    // Worker-backed empty sidebar: triggering the empty-area menu creates the first root node.
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString dbPath = tempDir.filePath(QStringLiteral("empty-vault.db"));

    QThread workerThread;
    ste::DatabaseWorker worker;
    worker.moveToThread(&workerThread);
    workerThread.start();

    window.bindDatabaseWorker(&worker);
    QSignalSpy openedSpy(&worker, &ste::DatabaseWorker::databaseOpened);
    QSignalSpy treeSpy(&worker, &ste::DatabaseWorker::treeNodesUpdated);

    const auto pass = makePassphrase("empty-sidebar-pass");
    QVERIFY(QMetaObject::invokeMethod(
        &worker, "openDatabase", Qt::QueuedConnection, Q_ARG(QString, dbPath),
        Q_ARG(std::shared_ptr<ste::SecureBuffer>, pass), Q_ARG(int, 30)));
    QVERIFY(openedSpy.wait(5000));
    QCOMPARE(window.nodeTreeModel()->rowCount(), 0);

    auto menu = window.createSidebarContextMenu(QModelIndex{});
    QVERIFY(menu != nullptr);
    findAction(menu.get(), QStringLiteral("addRootNodeAction"))->trigger();
    QVERIFY(treeSpy.wait(5000));
    QTRY_COMPARE(window.nodeTreeModel()->rowCount(), 1);

    window.bindDatabaseWorker(nullptr);
    QVERIFY(QMetaObject::invokeMethod(&worker, "closeDatabase", Qt::BlockingQueuedConnection,
                                      Q_ARG(bool, false), Q_ARG(int, 0),
                                      Q_ARG(QString, QString{})));
    workerThread.quit();
    QVERIFY(workerThread.wait(5000));
}

void TestSidebarTree::f2TriggersInlineRename() {
    ste::MainWindow window;
    window.nodeTreeModel()->resetFromMetadata({
        makeNode(1, std::nullopt, 0, QStringLiteral("Original")),
    });
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    QTreeView* treeView = window.sidebarTreeView();
    const QModelIndex idx = window.nodeTreeModel()->indexForNodeId(1);
    treeView->setCurrentIndex(idx);
    treeView->setFocus();
    QApplication::processEvents();

    QSignalSpy renameSpy(&window, &ste::MainWindow::renameNodeRequested);

    QTest::keyClick(treeView, Qt::Key_F2);
    QApplication::processEvents();

    auto* editor = treeView->findChild<QLineEdit*>();
    QVERIFY(editor != nullptr);
    editor->setText(QStringLiteral("  Renamed via F2  "));
    QTest::keyClick(editor, Qt::Key_Return);
    QApplication::processEvents();

    QCOMPARE(renameSpy.count(), 1);
    QCOMPARE(renameSpy.at(0).at(0).value<ste::NodeId>(), ste::NodeId{1});
    QCOMPARE(renameSpy.at(0).at(1).toString(), QStringLiteral("Renamed via F2"));
}

void TestSidebarTree::doubleClickExpandsCollapsedAndRenamesExpandedOrLeaf() {
    ste::MainWindow window;
    window.nodeTreeModel()->resetFromMetadata({
        makeNode(1, std::nullopt, 0, QStringLiteral("Parent")),
        makeNode(2, 1, 0, QStringLiteral("Child")),
        makeNode(3, std::nullopt, 1, QStringLiteral("Leaf")),
    });
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    QTreeView* treeView = window.sidebarTreeView();
    const QModelIndex parentIdx = window.nodeTreeModel()->indexForNodeId(1);
    const QModelIndex leafIdx = window.nodeTreeModel()->indexForNodeId(3);
    QVERIFY(!treeView->isExpanded(parentIdx));

    QSignalSpy renameSpy(&window, &ste::MainWindow::renameNodeRequested);

    // 1. First double-click on collapsed parent expands it without starting rename.
    const QPoint parentCenter = treeView->visualRect(parentIdx).center();
    QVERIFY(!parentCenter.isNull());
    QTest::mouseClick(treeView->viewport(), Qt::LeftButton, Qt::NoModifier, parentCenter);
    QTest::mouseDClick(treeView->viewport(), Qt::LeftButton, Qt::NoModifier, parentCenter);
    QApplication::processEvents();
    QVERIFY(treeView->isExpanded(parentIdx));
    QCOMPARE(treeView->findChild<QLineEdit*>(), nullptr);

    // 2. Second double-click on already-expanded parent activates inline rename (stays expanded).
    QTest::mouseClick(treeView->viewport(), Qt::LeftButton, Qt::NoModifier, parentCenter);
    QTest::mouseDClick(treeView->viewport(), Qt::LeftButton, Qt::NoModifier, parentCenter);
    QApplication::processEvents();
    QVERIFY(treeView->isExpanded(parentIdx));
    auto* parentEditor = treeView->findChild<QLineEdit*>();
    QVERIFY(parentEditor != nullptr);
    parentEditor->setText(QStringLiteral("Parent Renamed"));
    QTest::keyClick(parentEditor, Qt::Key_Return);
    QApplication::processEvents();

    QCOMPARE(renameSpy.count(), 1);
    QCOMPARE(renameSpy.at(0).at(0).value<ste::NodeId>(), ste::NodeId{1});
    QCOMPARE(renameSpy.at(0).at(1).toString(), QStringLiteral("Parent Renamed"));

    // 3. Double-click on leaf node activates inline rename immediately.
    const QPoint leafCenter = treeView->visualRect(leafIdx).center();
    QVERIFY(!leafCenter.isNull());
    QTest::mouseClick(treeView->viewport(), Qt::LeftButton, Qt::NoModifier, leafCenter);
    QTest::mouseDClick(treeView->viewport(), Qt::LeftButton, Qt::NoModifier, leafCenter);
    QApplication::processEvents();
    auto* leafEditor = treeView->findChild<QLineEdit*>();
    QVERIFY(leafEditor != nullptr);
    leafEditor->setText(QStringLiteral("Leaf Renamed"));
    QTest::keyClick(leafEditor, Qt::Key_Return);
    QApplication::processEvents();

    QCOMPARE(renameSpy.count(), 2);
    QCOMPARE(renameSpy.at(1).at(0).value<ste::NodeId>(), ste::NodeId{3});
    QCOMPARE(renameSpy.at(1).at(1).toString(), QStringLiteral("Leaf Renamed"));
}

void TestSidebarTree::deleteConfirmationsSingleAndDouble() {
    ste::MainWindow window;
    window.nodeTreeModel()->resetFromMetadata({
        makeNode(10, std::nullopt, 0, QStringLiteral("Secret Note")),
    });

    const QModelIndex idx = window.nodeTreeModel()->indexForNodeId(10);
    QSignalSpy trashSpy(&window, &ste::MainWindow::moveToTrashRequested);
    QSignalSpy permSpy(&window, &ste::MainWindow::deletePermanentlyRequested);

    // 1. Move to trash: declined -> no signal, 1 confirmation call.
    int confirmCalls = 0;
    window.setConfirmationCallback(
        [&confirmCalls](const QString&, const QString&, bool isDestructive) {
            ++confirmCalls;
            Q_UNUSED(isDestructive);
            return false;
        });
    {
        auto menu = window.createSidebarContextMenu(idx);
        findAction(menu.get(), QStringLiteral("moveToTrashAction"))->trigger();
    }
    QCOMPARE(confirmCalls, 1);
    QCOMPARE(trashSpy.count(), 0);

    // 2. Move to trash: accepted -> emits signal, 1 non-destructive call.
    confirmCalls = 0;
    bool sawDestructive = false;
    window.setConfirmationCallback(
        [&confirmCalls, &sawDestructive](const QString&, const QString&, bool isDestructive) {
            ++confirmCalls;
            sawDestructive = isDestructive;
            return true;
        });
    {
        auto menu = window.createSidebarContextMenu(idx);
        findAction(menu.get(), QStringLiteral("moveToTrashAction"))->trigger();
    }
    QCOMPARE(confirmCalls, 1);
    QVERIFY(!sawDestructive);
    QCOMPARE(trashSpy.count(), 1);
    QCOMPARE(trashSpy.at(0).at(0).value<ste::NodeId>(), ste::NodeId{10});

    // 3. Delete permanently: first confirmation declined -> stops after 1 call, no signal.
    confirmCalls = 0;
    window.setConfirmationCallback([&confirmCalls](const QString&, const QString&, bool) {
        ++confirmCalls;
        return false;
    });
    {
        auto menu = window.createSidebarContextMenu(idx);
        findAction(menu.get(), QStringLiteral("deletePermanentlyAction"))->trigger();
    }
    QCOMPARE(confirmCalls, 1);
    QCOMPARE(permSpy.count(), 0);

    // 4. Delete permanently: first accepted, second declined -> 2 calls, no signal.
    confirmCalls = 0;
    window.setConfirmationCallback([&confirmCalls](const QString&, const QString&, bool) {
        ++confirmCalls;
        return confirmCalls == 1;
    });
    {
        auto menu = window.createSidebarContextMenu(idx);
        findAction(menu.get(), QStringLiteral("deletePermanentlyAction"))->trigger();
    }
    QCOMPARE(confirmCalls, 2);
    QCOMPARE(permSpy.count(), 0);

    // 5. Delete permanently: both accepted -> 2 destructive calls, emits signal.
    confirmCalls = 0;
    int destructiveCalls = 0;
    window.setConfirmationCallback(
        [&confirmCalls, &destructiveCalls](const QString&, const QString&, bool isDestructive) {
            ++confirmCalls;
            if (isDestructive) {
                ++destructiveCalls;
            }
            return true;
        });
    {
        auto menu = window.createSidebarContextMenu(idx);
        findAction(menu.get(), QStringLiteral("deletePermanentlyAction"))->trigger();
    }
    QCOMPARE(confirmCalls, 2);
    QCOMPARE(destructiveCalls, 2);
    QCOMPARE(permSpy.count(), 1);
    QCOMPARE(permSpy.at(0).at(0).value<ste::NodeId>(), ste::NodeId{10});
}

void TestSidebarTree::preservesExpandedBranchesAcrossMutations() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString dbPath = tempDir.filePath(QStringLiteral("expand_state.db"));

    QThread workerThread;
    ste::DatabaseWorker worker;
    worker.moveToThread(&workerThread);
    workerThread.start();

    ste::MainWindow window;
    window.setConfirmationCallback([](const QString&, const QString&, bool) { return true; });
    window.bindDatabaseWorker(&worker);

    {
        QSignalSpy openedSpy(&worker, &ste::DatabaseWorker::databaseOpened);
        auto pass = makePassphrase("expandkey123");
        QVERIFY(QMetaObject::invokeMethod(
            &worker, "openDatabase", Qt::QueuedConnection, Q_ARG(QString, dbPath),
            Q_ARG(std::shared_ptr<ste::SecureBuffer>, pass), Q_ARG(int, 30)));
        QVERIFY(openedSpy.wait(5000));
        QCOMPARE(openedSpy.at(0).at(0).toBool(), true);
    }

    QSignalSpy treeSpy(&worker, &ste::DatabaseWorker::treeNodesUpdated);
    QSignalSpy trashSpy(&worker, &ste::DatabaseWorker::trashNodesLoaded);

    auto createSeedNode = [&](std::optional<ste::NodeId> parentId, int sortOrder,
                              const QString& title) -> ste::NodeId {
        ste::NodeId createdId = 0;
        const bool invoked =
            QMetaObject::invokeMethod(&worker, "createNode", Qt::QueuedConnection,
                                      Q_ARG(std::optional<ste::NodeId>, parentId),
                                      Q_ARG(int, sortOrder), Q_ARG(QString, title));
        if (!invoked || !treeSpy.wait(5000)) {
            return 0;
        }
        createdId = *treeSpy.at(0).at(1).value<std::optional<ste::NodeId>>();
        treeSpy.clear();
        return createdId;
    };

    const ste::NodeId workId = createSeedNode(std::nullopt, 0, QStringLiteral("Work"));
    const ste::NodeId specsId = createSeedNode(workId, 0, QStringLiteral("Specs"));
    const ste::NodeId archId = createSeedNode(specsId, 0, QStringLiteral("Architecture"));
    const ste::NodeId meetingNotesId = createSeedNode(workId, 1, QStringLiteral("Meeting Notes"));
    const ste::NodeId personalId = createSeedNode(std::nullopt, 1, QStringLiteral("Personal"));
    const ste::NodeId journalId = createSeedNode(personalId, 0, QStringLiteral("Journal"));
    const ste::NodeId archiveId = createSeedNode(std::nullopt, 2, QStringLiteral("Archive"));
    const ste::NodeId oldNoteId = createSeedNode(archiveId, 0, QStringLiteral("Old Note"));
    QVERIFY(workId != 0 && specsId != 0 && archId != 0 && meetingNotesId != 0);
    QVERIFY(personalId != 0 && journalId != 0 && archiveId != 0 && oldNoteId != 0);

    QTRY_VERIFY(window.nodeTreeModel()->indexForNodeId(oldNoteId).isValid());

    QTreeView* treeView = window.sidebarTreeView();
    ste::NodeTreeModel* model = window.nodeTreeModel();

    // Expand Work, Specs, and Personal; keep Archive deliberately collapsed.
    treeView->expand(model->indexForNodeId(workId));
    treeView->expand(model->indexForNodeId(specsId));
    treeView->expand(model->indexForNodeId(personalId));
    treeView->collapse(model->indexForNodeId(archiveId));

    auto verifyExpansionState = [&](bool expectMeetingNotesExpanded) {
        QVERIFY(treeView->isExpanded(model->indexForNodeId(workId)));
        QVERIFY(treeView->isExpanded(model->indexForNodeId(specsId)));
        QVERIFY(treeView->isExpanded(model->indexForNodeId(personalId)));
        QVERIFY(!treeView->isExpanded(model->indexForNodeId(archiveId)));
        QCOMPARE(treeView->isExpanded(model->indexForNodeId(meetingNotesId)),
                 expectMeetingNotesExpanded);
    };

    verifyExpansionState(false);

    // 1. Add sibling to Meeting Notes -> Specs (above) and Personal (below) stay expanded.
    ste::NodeId siblingId = 0;
    {
        emit window.addSiblingRequested(meetingNotesId);
        QVERIFY(treeSpy.wait(5000));
        siblingId = *treeSpy.at(0).at(1).value<std::optional<ste::NodeId>>();
        treeSpy.clear();
        QTRY_COMPARE(model->rowCount(model->indexForNodeId(workId)), 3);
        verifyExpansionState(false);
        QCOMPARE(model->nodeIdForIndex(treeView->currentIndex()), siblingId);
    }

    // 2. Add child to Meeting Notes -> Meeting Notes expands, unaffected branches stay expanded.
    ste::NodeId childId = 0;
    {
        emit window.addChildRequested(meetingNotesId);
        QVERIFY(treeSpy.wait(5000));
        childId = *treeSpy.at(0).at(1).value<std::optional<ste::NodeId>>();
        treeSpy.clear();
        QTRY_COMPARE(model->rowCount(model->indexForNodeId(meetingNotesId)), 1);
        verifyExpansionState(true);
        QCOMPARE(model->nodeIdForIndex(treeView->currentIndex()), childId);
    }

    // 3. Rename Meeting Notes -> all expanded branches stay expanded.
    {
        emit window.renameNodeRequested(meetingNotesId, QStringLiteral("Weekly Sync"));
        QVERIFY(treeSpy.wait(5000));
        treeSpy.clear();
        QTRY_COMPARE(model->titleForNodeId(meetingNotesId), QStringLiteral("Weekly Sync"));
        verifyExpansionState(true);
    }

    // 4. Duplicate Meeting Notes -> all expanded branches stay expanded.
    ste::NodeId dupId = 0;
    {
        emit window.duplicateNodeRequested(meetingNotesId);
        QVERIFY(treeSpy.wait(5000));
        dupId = *treeSpy.at(0).at(1).value<std::optional<ste::NodeId>>();
        treeSpy.clear();
        QTRY_COMPARE(model->rowCount(model->indexForNodeId(workId)), 4);
        verifyExpansionState(true);
        QCOMPARE(model->nodeIdForIndex(treeView->currentIndex()), dupId);
    }

    // 5. Move sibling 1 level up to root -> all expanded branches stay expanded.
    {
        const auto target = model->moveLevelUpTarget(siblingId);
        QVERIFY(target.has_value());
        emit window.moveNodeRequested(siblingId, target->parentId, target->row);
        QVERIFY(treeSpy.wait(5000));
        treeSpy.clear();
        QTRY_COMPARE(model->rowCount(), 4);
        verifyExpansionState(true);
    }

    // 6. Move sibling node to trash -> all expanded branches stay expanded.
    {
        emit window.moveToTrashRequested(siblingId);
        QVERIFY(trashSpy.wait(5000));
        treeSpy.clear();
        trashSpy.clear();
        QTRY_COMPARE(model->rowCount(), 3);
        verifyExpansionState(true);
    }

    // 7. Restore sibling node from TrashDialog -> all expanded branches stay expanded.
    {
        window.openTrashAction()->trigger();
        QVERIFY(trashSpy.wait(5000));
        ste::TrashDialog* trashDialog = window.trashDialog();
        QVERIFY(trashDialog != nullptr);
        QTRY_COMPARE(trashDialog->itemCount(), 1);
        trashSpy.clear();

        auto* trashList = trashDialog->findChild<QTreeWidget*>(QStringLiteral("trashListWidget"));
        QVERIFY(trashList != nullptr);
        trashList->setCurrentItem(trashList->topLevelItem(0));
        trashDialog->findChild<QPushButton*>(QStringLiteral("restoreButton"))->click();
        QVERIFY(trashSpy.wait(5000));
        QTRY_COMPARE(model->rowCount(), 4);
        verifyExpansionState(true);
    }

    window.bindDatabaseWorker(nullptr);
    QVERIFY(QMetaObject::invokeMethod(&worker, "closeDatabase", Qt::BlockingQueuedConnection,
                                      Q_ARG(bool, false), Q_ARG(int, 0),
                                      Q_ARG(QString, QString{})));
    workerThread.quit();
    QVERIFY(workerThread.wait(5000));
}

void TestSidebarTree::contextMenuCopyCutPasteAndCycleProtection() {
    ste::MainWindow window;
    ste::NodeTreeModel* model = window.nodeTreeModel();
    model->resetFromMetadata({
        makeNode(1, std::nullopt, 0, QStringLiteral("Parent")),
        makeNode(2, 1, 0, QStringLiteral("Child")),
        makeNode(3, std::nullopt, 1, QStringLiteral("Target")),
    });

    // Initially paste is disabled on both node and empty menus.
    {
        auto menu = window.createSidebarContextMenu(model->indexForNodeId(1));
        QAction* paste = findAction(menu.get(), QStringLiteral("pasteNodeAction"));
        QVERIFY(paste != nullptr && !paste->isEnabled());
        QVERIFY(findAction(menu.get(), QStringLiteral("copyNodeAction")) != nullptr);
        QVERIFY(findAction(menu.get(), QStringLiteral("cutNodeAction")) != nullptr);
    }

    // Copy Parent -> paste enabled on Target; emits copyNodeToParentRequested and stays copyable.
    {
        auto menu = window.createSidebarContextMenu(model->indexForNodeId(1));
        findAction(menu.get(), QStringLiteral("copyNodeAction"))->trigger();
    }
    {
        auto menu = window.createSidebarContextMenu(model->indexForNodeId(3));
        QAction* paste = findAction(menu.get(), QStringLiteral("pasteNodeAction"));
        QVERIFY(paste->isEnabled());
        QSignalSpy copySpy(&window, &ste::MainWindow::copyNodeToParentRequested);
        paste->trigger();
        QCOMPARE(copySpy.count(), 1);
        QCOMPARE(copySpy.at(0).at(0).value<ste::NodeId>(), ste::NodeId{1});
        QCOMPARE(copySpy.at(0).at(1).value<std::optional<ste::NodeId>>(),
                 std::optional<ste::NodeId>{3});
        QCOMPARE(copySpy.at(0).at(2).toInt(), 0);
    }

    // Copy remains available for a second paste into root (empty area).
    {
        auto emptyMenu = window.createSidebarContextMenu(QModelIndex{});
        QAction* pasteRoot = findAction(emptyMenu.get(), QStringLiteral("pasteNodeAction"));
        QVERIFY(pasteRoot != nullptr && pasteRoot->isEnabled());
        QSignalSpy copySpy(&window, &ste::MainWindow::copyNodeToParentRequested);
        pasteRoot->trigger();
        QCOMPARE(copySpy.count(), 1);
        QVERIFY(!copySpy.at(0).at(1).value<std::optional<ste::NodeId>>().has_value());
        QCOMPARE(copySpy.at(0).at(2).toInt(), 2);
    }

    // Cut Parent -> marks Parent as cut (dimmed foreground), blocks paste into self & Child.
    {
        auto menu = window.createSidebarContextMenu(model->indexForNodeId(1));
        findAction(menu.get(), QStringLiteral("cutNodeAction"))->trigger();
    }
    QCOMPARE(model->cutNodeId(), ste::NodeId{1});
    QVERIFY(model->data(model->indexForNodeId(1), Qt::ForegroundRole).isValid());
    {
        auto selfMenu = window.createSidebarContextMenu(model->indexForNodeId(1));
        QVERIFY(!findAction(selfMenu.get(), QStringLiteral("pasteNodeAction"))->isEnabled());
        auto childMenu = window.createSidebarContextMenu(model->indexForNodeId(2));
        QVERIFY(!findAction(childMenu.get(), QStringLiteral("pasteNodeAction"))->isEnabled());
    }

    // Paste cut Parent into Target -> emits moveNodeRequested and clears clipboard + dimmed state.
    {
        auto targetMenu = window.createSidebarContextMenu(model->indexForNodeId(3));
        QAction* paste = findAction(targetMenu.get(), QStringLiteral("pasteNodeAction"));
        QVERIFY(paste->isEnabled());
        QSignalSpy moveSpy(&window, &ste::MainWindow::moveNodeRequested);
        paste->trigger();
        QCOMPARE(moveSpy.count(), 1);
        QCOMPARE(moveSpy.at(0).at(0).value<ste::NodeId>(), ste::NodeId{1});
        QCOMPARE(moveSpy.at(0).at(1).value<std::optional<ste::NodeId>>(),
                 std::optional<ste::NodeId>{3});
    }
    QCOMPARE(model->cutNodeId(), ste::NodeId{0});
    {
        auto targetMenu = window.createSidebarContextMenu(model->indexForNodeId(3));
        QVERIFY(!findAction(targetMenu.get(), QStringLiteral("pasteNodeAction"))->isEnabled());
    }
}

void TestSidebarTree::endToEndWorkerPersistenceAndTrashRoundTrip() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString dbPath = tempDir.filePath(QStringLiteral("ui_roundtrip.db"));

    QThread workerThread;
    ste::DatabaseWorker worker;
    worker.moveToThread(&workerThread);
    workerThread.start();

    ste::MainWindow window;
    window.setConfirmationCallback([](const QString&, const QString&, bool) { return true; });
    window.bindDatabaseWorker(&worker);

    // Open DB on worker thread
    {
        QSignalSpy openedSpy(&worker, &ste::DatabaseWorker::databaseOpened);
        auto pass = makePassphrase("uikey1234");
        QVERIFY(QMetaObject::invokeMethod(
            &worker, "openDatabase", Qt::QueuedConnection, Q_ARG(QString, dbPath),
            Q_ARG(std::shared_ptr<ste::SecureBuffer>, pass), Q_ARG(int, 30)));
        QVERIFY(openedSpy.wait(5000));
        QCOMPARE(openedSpy.at(0).at(0).toBool(), true);
    }

    QSignalSpy treeSpy(&worker, &ste::DatabaseWorker::treeNodesUpdated);
    QSignalSpy trashSpy(&worker, &ste::DatabaseWorker::trashNodesLoaded);

    // Seed initial root node
    ste::NodeId rootId = 0;
    {
        QVERIFY(QMetaObject::invokeMethod(&worker, "createNode", Qt::QueuedConnection,
                                          Q_ARG(std::optional<ste::NodeId>, std::nullopt),
                                          Q_ARG(int, 0), Q_ARG(QString, QStringLiteral("Inbox"))));
        QVERIFY(treeSpy.wait(5000));
        rootId = *treeSpy.at(0).at(1).value<std::optional<ste::NodeId>>();
        QTRY_COMPARE(window.nodeTreeModel()->rowCount(), 1);
        QCOMPARE(window.nodeTreeModel()->nodeIdForIndex(window.sidebarTreeView()->currentIndex()),
                 rootId);
        treeSpy.clear();
    }

    // Add child via MainWindow signal -> refreshes model, expands parent, focuses child
    ste::NodeId childId = 0;
    {
        emit window.addChildRequested(rootId);
        QVERIFY(treeSpy.wait(5000));
        childId = *treeSpy.at(0).at(1).value<std::optional<ste::NodeId>>();
        QTRY_COMPARE(
            window.nodeTreeModel()->rowCount(window.nodeTreeModel()->indexForNodeId(rootId)), 1);
        QCOMPARE(window.nodeTreeModel()->nodeIdForIndex(window.sidebarTreeView()->currentIndex()),
                 childId);
        QVERIFY(
            window.sidebarTreeView()->isExpanded(window.nodeTreeModel()->indexForNodeId(rootId)));
        treeSpy.clear();
    }

    // Rename child via MainWindow signal
    {
        emit window.renameNodeRequested(childId, QStringLiteral("Child Note"));
        QVERIFY(treeSpy.wait(5000));
        QTRY_COMPARE(window.nodeTreeModel()->titleForNodeId(childId), QStringLiteral("Child Note"));
        treeSpy.clear();
    }

    // Duplicate child via MainWindow signal -> focuses duplicated node
    ste::NodeId dupId = 0;
    {
        emit window.duplicateNodeRequested(childId);
        QVERIFY(treeSpy.wait(5000));
        dupId = *treeSpy.at(0).at(1).value<std::optional<ste::NodeId>>();
        QVERIFY(dupId != childId);
        QTRY_COMPARE(
            window.nodeTreeModel()->rowCount(window.nodeTreeModel()->indexForNodeId(rootId)), 2);
        QCOMPARE(window.nodeTreeModel()->nodeIdForIndex(window.sidebarTreeView()->currentIndex()),
                 dupId);
        treeSpy.clear();
    }

    // Add sibling of childId
    {
        emit window.addSiblingRequested(childId);
        QVERIFY(treeSpy.wait(5000));
        QTRY_COMPARE(
            window.nodeTreeModel()->rowCount(window.nodeTreeModel()->indexForNodeId(rootId)), 3);
        treeSpy.clear();
    }

    // Move duplicated node to trash via MainWindow signal
    {
        emit window.moveToTrashRequested(dupId);
        QVERIFY(trashSpy.wait(5000));
        QTRY_COMPARE(
            window.nodeTreeModel()->rowCount(window.nodeTreeModel()->indexForNodeId(rootId)), 2);
        treeSpy.clear();
        trashSpy.clear();
    }

    // Open TrashDialog via menu action -> fetches trash nodes
    QVERIFY(window.openTrashAction() != nullptr);
    window.openTrashAction()->trigger();
    QVERIFY(trashSpy.wait(5000));
    ste::TrashDialog* trashDialog = window.trashDialog();
    QVERIFY(trashDialog != nullptr);
    trashDialog->setConfirmationCallback([](const QString&, const QString&) { return true; });
    QTRY_COMPARE(trashDialog->itemCount(), 1);
    trashSpy.clear();

    // Restore from TrashDialog -> node reappears in tree and trash is empty
    auto* trashList = trashDialog->findChild<QTreeWidget*>(QStringLiteral("trashListWidget"));
    QVERIFY(trashList != nullptr);
    trashList->setCurrentItem(trashList->topLevelItem(0));
    trashDialog->findChild<QPushButton*>(QStringLiteral("restoreButton"))->click();
    QVERIFY(trashSpy.wait(5000));
    QTRY_COMPARE(trashDialog->itemCount(), 0);
    QTRY_COMPARE(window.nodeTreeModel()->rowCount(window.nodeTreeModel()->indexForNodeId(rootId)),
                 3);
    trashSpy.clear();

    // Move childId to trash and empty trash via TrashDialog
    emit window.moveToTrashRequested(childId);
    QVERIFY(trashSpy.wait(5000));
    QTRY_COMPARE(trashDialog->itemCount(), 1);
    trashSpy.clear();

    trashDialog->findChild<QPushButton*>(QStringLiteral("emptyTrashButton"))->click();
    QVERIFY(trashSpy.wait(5000));
    QTRY_COMPARE(trashDialog->itemCount(), 0);
    QTRY_COMPARE(window.nodeTreeModel()->rowCount(window.nodeTreeModel()->indexForNodeId(rootId)),
                 2);

    // Unbind worker cleanly
    window.bindDatabaseWorker(nullptr);

    QVERIFY(QMetaObject::invokeMethod(&worker, "closeDatabase", Qt::BlockingQueuedConnection,
                                      Q_ARG(bool, false), Q_ARG(int, 0),
                                      Q_ARG(QString, QString{})));
    workerThread.quit();
    QVERIFY(workerThread.wait(5000));
}

void TestSidebarTree::hidesGuideLinesForParentsAndKeepsLeafGuides() {
    ste::MainWindow window;
    window.resize(420, 480);
    ste::NodeTreeModel* model = window.nodeTreeModel();
    QTreeView* treeView = window.sidebarTreeView();
    QVERIFY(model != nullptr);
    QVERIFY(treeView != nullptr);

    model->resetFromMetadata({
        makeNode(1, std::nullopt, 0, QStringLiteral("IFSC")),
        makeNode(2, 1, 0, QStringLiteral("521")),
        makeNode(3, 2, 0, QStringLiteral("521-child")),
        makeNode(4, 1, 1, QStringLiteral("621")),
        makeNode(5, 4, 0, QStringLiteral("Leaf A")),
        makeNode(6, 4, 1, QStringLiteral("Leaf B")),
        makeNode(7, 1, 2, QStringLiteral("721")),
        makeNode(8, 7, 0, QStringLiteral("721-child")),
        makeNode(9, 1, 3, QStringLiteral("821")),
        makeNode(10, 9, 0, QStringLiteral("821-child")),
        makeNode(11, 1, 4, QStringLiteral("Leaf After Collapsed")),
    });

    const QModelIndex rootIdx = model->indexForNodeId(1);
    const QModelIndex idx521 = model->indexForNodeId(2);
    const QModelIndex idx621 = model->indexForNodeId(4);
    const QModelIndex idxLeafA = model->indexForNodeId(5);
    const QModelIndex idxLeafB = model->indexForNodeId(6);
    const QModelIndex idx721 = model->indexForNodeId(7);
    const QModelIndex idx821 = model->indexForNodeId(9);
    const QModelIndex idxLeafAfter = model->indexForNodeId(11);

    treeView->expand(rootIdx);
    treeView->expand(idx621);
    treeView->collapse(idx521);
    treeView->collapse(idx721);
    treeView->collapse(idx821);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QApplication::processEvents();

    QImage img(treeView->viewport()->size(), QImage::Format_ARGB32);
    img.fill(Qt::black);
    treeView->viewport()->render(&img);

    const auto isLit = [&img](int x, int y) {
        if (x < 0 || y < 0 || x >= img.width() || y >= img.height()) {
            return false;
        }
        const QColor c = img.pixelColor(x, y);
        return c.red() > 80 || c.green() > 80 || c.blue() > 80;
    };
    const int indent = treeView->indentation();
    const auto branchCenterX = [treeView, indent](const QModelIndex& idx) {
        return (treeView->visualRect(idx).left() - 1) - (indent / 2);
    };

    const int depth1X = branchCenterX(idx521);
    const int depth2X = branchCenterX(idxLeafA);

    const QRect r521 = treeView->visualRect(idx521);
    const QRect r621 = treeView->visualRect(idx621);
    const QRect rLeafA = treeView->visualRect(idxLeafA);
    const QRect rLeafB = treeView->visualRect(idxLeafB);
    const QRect r721 = treeView->visualRect(idx721);
    const QRect r821 = treeView->visualRect(idx821);
    const QRect rLeafAfter = treeView->visualRect(idxLeafAfter);

    // 1. Collapsed parent (521) -> expanded parent (621): NO vertical line across boundary.
    QVERIFY(!isLit(depth1X, r521.bottom()));
    QVERIFY(!isLit(depth1X, r621.top()));

    // 2. Expanded parent (621) -> next sibling (721): NO guide line along children or into 721.
    QVERIFY(!isLit(depth1X, r621.bottom()));
    QVERIFY(!isLit(depth1X, rLeafA.center().y()));
    QVERIFY(!isLit(depth1X, rLeafB.center().y()));
    QVERIFY(!isLit(depth1X, r721.top()));

    // 3. Leaf siblings (Leaf A -> Leaf B): guide line KEPT across boundary.
    QVERIFY(isLit(depth2X, rLeafA.bottom()));
    QVERIFY(isLit(depth2X, rLeafB.top()));

    // 4. Collapsed parent (721) -> collapsed parent (821): NO vertical line across boundary.
    QVERIFY(!isLit(depth1X, r721.bottom()));
    QVERIFY(!isLit(depth1X, r821.top()));

    // 5. Collapsed parent (821) -> leaf (Leaf After Collapsed): NO dangling upper stub above leaf.
    QVERIFY(!isLit(depth1X, r821.bottom()));
    QVERIFY(!isLit(depth1X, rLeafAfter.top()));
    QVERIFY(isLit(depth1X, rLeafAfter.center().y()));
}

QTEST_MAIN(TestSidebarTree)
#include "test_sidebar_tree.moc"
