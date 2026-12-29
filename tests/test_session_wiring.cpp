#include "app/SessionController.h"
#include "models/NodeTreeModel.h"
#include "persistence/DatabaseWorker.h"
#include "ui/MainToolbar.h"
#include "ui/MainWindow.h"
#include "ui/NoteEditor.h"
#include "utils/Types.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QDate>
#include <QDateTime>
#include <QElapsedTimer>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QModelIndex>
#include <QSignalSpy>
#include <QStatusBar>
#include <QTextDocument>
#include <QTime>
#include <QTimer>
#include <QTreeView>
#include <QWindowStateChangeEvent>
#include <QtTest/QtTest>

#include <vector>

using ste::DatabaseWorker;
using ste::MainToolbar;
using ste::MainWindow;
using ste::NodeContent;
using ste::NodeMeta;
using ste::NodeTreeModel;
using ste::NoteEditor;
using ste::SessionController;

namespace {

std::vector<NodeMeta> makeSampleNodes() {
    return {
        NodeMeta{.id = 1,
                 .parentId = std::nullopt,
                 .sortOrder = 0,
                 .title = QStringLiteral("First Note")},
        NodeMeta{.id = 2,
                 .parentId = std::nullopt,
                 .sortOrder = 1,
                 .title = QStringLiteral("Second Note")},
    };
}

} // namespace

class TestSessionWiring : public QObject {
    Q_OBJECT

private slots:
    void toolbarSaveStatusPreservesThreeElementLayout();
    void nodeSwitchingCachingAndDirtyTracking();
    void invalidateAndClearSession();
    void minimizeAndRestoreHibernationHooks();
    void closeEventFlushesPendingChanges();
    void saveErrorUpdatesToolbarIndicator();
};

void TestSessionWiring::toolbarSaveStatusPreservesThreeElementLayout() {
    MainWindow window;
    MainToolbar* toolbar = window.mainToolbar();
    QVERIFY(toolbar != nullptr);

    // FR-08: no separate menu bar or status bar.
    QCOMPARE(window.findChild<QMenuBar*>(), nullptr);
    QCOMPARE(window.findChild<QStatusBar*>(), nullptr);

    QLabel* statusLabel = toolbar->saveStatusLabel();
    QVERIFY(statusLabel != nullptr);
    QCOMPARE(statusLabel->objectName(), QStringLiteral("saveStatusLabel"));
    QVERIFY(statusLabel->text().isEmpty());

    // FR-07: Dirty
    toolbar->setSaveStatus(SessionController::SaveState::Dirty);
    QCOMPARE(statusLabel->text(), QStringLiteral("Unsaved"));
    QVERIFY(statusLabel->toolTip().contains(QStringLiteral("Pending"), Qt::CaseInsensitive));

    // FR-07: Saving
    toolbar->setSaveStatus(SessionController::SaveState::Saving);
    QCOMPARE(statusLabel->text(), QStringLiteral("Saving..."));

    // FR-07: Saved with timestamp
    const QDateTime fixedTime(QDate(2026, 12, 29), QTime(14, 25, 36));
    toolbar->setSaveStatus(SessionController::SaveState::Saved, fixedTime);
    QVERIFY(statusLabel->text().startsWith(QStringLiteral("Saved ")));
    QVERIFY(statusLabel->text().contains(QStringLiteral("14:25:36")));
    QVERIFY(statusLabel->toolTip().contains(QStringLiteral("14:25:36")));

    // FR-07: Saved without valid timestamp
    toolbar->setSaveStatus(SessionController::SaveState::Saved);
    QCOMPARE(statusLabel->text(), QStringLiteral("Saved"));

    // FR-07: Error with and without message
    toolbar->setSaveStatus(SessionController::SaveState::Error, QDateTime{},
                           QStringLiteral("Permission denied"));
    QCOMPARE(statusLabel->text(), QStringLiteral("Save error"));
    QVERIFY(statusLabel->toolTip().contains(QStringLiteral("Permission denied")));

    toolbar->setSaveStatus(SessionController::SaveState::Error);
    QCOMPARE(statusLabel->text(), QStringLiteral("Save error"));
    QVERIFY(!statusLabel->toolTip().isEmpty());

    // Back to Clean
    toolbar->setSaveStatus(SessionController::SaveState::Clean);
    QVERIFY(statusLabel->text().isEmpty());
}

void TestSessionWiring::nodeSwitchingCachingAndDirtyTracking() {
    MainWindow window;
    DatabaseWorker worker;
    window.bindDatabaseWorker(&worker);

    SessionController* session = window.sessionController();
    NoteEditor* editor = window.noteEditor();
    MainToolbar* toolbar = window.mainToolbar();
    NodeTreeModel* model = window.nodeTreeModel();
    QTreeView* treeView = window.sidebarTreeView();
    QVERIFY(session != nullptr);
    QVERIFY(editor != nullptr);
    QVERIFY(toolbar != nullptr);
    QVERIFY(model != nullptr);
    QVERIFY(treeView != nullptr);

    // Verify bindDatabaseWorker wired SessionController <-> DatabaseWorker, then detach
    // the unopened worker's fetch/save slots so the test can deterministically simulate responses.
    QVERIFY(QObject::disconnect(session, &SessionController::requestFetchNodeContent, &worker,
                                &DatabaseWorker::fetchNodeContent));
    QVERIFY(QObject::disconnect(session, &SessionController::requestSaveNodeContent, &worker,
                                &DatabaseWorker::saveNodeContent));

    QSignalSpy fetchSpy(session, &SessionController::requestFetchNodeContent);
    QSignalSpy saveSpy(session, &SessionController::requestSaveNodeContent);

    emit worker.treeNodesUpdated(makeSampleNodes(), std::nullopt);
    QTRY_VERIFY(model->indexForNodeId(1).isValid());
    const QModelIndex idx1 = model->indexForNodeId(1);
    const QModelIndex idx2 = model->indexForNodeId(2);
    QVERIFY(idx1.isValid());
    QVERIFY(idx2.isValid());

    // Select node 1 -> should request fetch from worker.
    treeView->setCurrentIndex(idx1);
    QCOMPARE(session->activeNodeId(), std::optional<ste::NodeId>(1));
    QCOMPARE(fetchSpy.count(), 1);
    QCOMPARE(fetchSpy.at(0).at(0).value<ste::NodeId>(), 1);

    // Deliver node 1 content via worker signal (QueuedConnection).
    const NodeContent content1{.nodeId = 1,
                               .html = QStringLiteral("<p>Hello Note 1</p>"),
                               .plainText = QStringLiteral("Hello Note 1")};
    emit worker.nodeContentLoaded(1, content1, QString{});
    QTRY_COMPARE(editor->toPlainText(), QStringLiteral("Hello Note 1"));

    // Programmatic note load must NOT mark the document dirty.
    QVERIFY(!session->isDirty());
    QVERIFY(!editor->document()->isModified());
    QVERIFY(toolbar->saveStatusLabel()->text().isEmpty());
    QVERIFY(session->cache().contains(1));

    // User edits node 1 -> dirty tracking + FR-07 toolbar indicator update.
    editor->setPlainText(QStringLiteral("Edited Note 1"));
    QVERIFY(session->isDirty());
    QCOMPARE(session->saveState(), SessionController::SaveState::Dirty);
    QCOMPARE(toolbar->saveStatusLabel()->text(), QStringLiteral("Unsaved"));

    // Flush active node 1 -> verify Saving -> Saved HH:mm:ss in toolbar (FR-07).
    QVERIFY(session->flushNow());
    QCOMPARE(saveSpy.count(), 1);
    QCOMPARE(saveSpy.at(0).at(0).value<ste::NodeId>(), 1);
    QCOMPARE(saveSpy.at(0).at(2).toString(), QStringLiteral("Edited Note 1"));
    QCOMPARE(toolbar->saveStatusLabel()->text(), QStringLiteral("Saving..."));

    emit worker.nodeSaved(1, true, QString{});
    QTRY_VERIFY(!session->isSaveInFlight());
    QVERIFY(toolbar->saveStatusLabel()->text().startsWith(QStringLiteral("Saved ")));
    QVERIFY(!session->isDirty());
    QVERIFY(!editor->document()->isModified());

    // Edit again using a real undoable edit and switch to node 2 -> flushes node 1 first and
    // fetches node 2.
    editor->selectAll();
    editor->insertPlainText(QStringLiteral("Edited Note 1 v2"));
    QVERIFY(session->isDirty());
    QVERIFY(editor->document()->isUndoAvailable());
    treeView->setCurrentIndex(idx2);
    QCOMPARE(saveSpy.count(), 2);
    QCOMPARE(saveSpy.at(1).at(0).value<ste::NodeId>(), 1);
    QCOMPARE(saveSpy.at(1).at(2).toString(), QStringLiteral("Edited Note 1 v2"));
    QCOMPARE(fetchSpy.count(), 2);
    QCOMPARE(fetchSpy.at(1).at(0).value<ste::NodeId>(), 2);

    emit worker.nodeSaved(1, true, QString{});
    QTRY_VERIFY(!session->isSaveInFlight());
    // Save triggered by node switch must still update the toolbar "Saved HH:mm:ss" status (FR-07).
    QCOMPARE(session->saveState(), SessionController::SaveState::Saved);
    QVERIFY(toolbar->saveStatusLabel()->text().startsWith(QStringLiteral("Saved ")));

    // Deliver load completion for node 2.
    const NodeContent content2{.nodeId = 2,
                               .html = QStringLiteral("<p>Hello Note 2</p>"),
                               .plainText = QStringLiteral("Hello Note 2")};
    emit worker.nodeContentLoaded(2, content2, QString{});
    QTRY_COMPARE(editor->toPlainText(), QStringLiteral("Hello Note 2"));
    QVERIFY(!session->isDirty());

    // Switch back to node 1 -> served from NoteCache without a new fetch, and Undo/Redo survives.
    const qsizetype fetchCountBefore = fetchSpy.count();
    treeView->setCurrentIndex(idx1);
    QCOMPARE(fetchSpy.count(), fetchCountBefore);
    QCOMPARE(editor->toPlainText(), QStringLiteral("Edited Note 1 v2"));
    QVERIFY(!session->isDirty());

    // Per-node Undo/Redo stack must survive switching away and back (FR-13).
    QVERIFY(editor->document()->isUndoAvailable());
    editor->undo();
    QCOMPARE(editor->toPlainText(), QStringLiteral("Edited Note 1"));
    editor->redo();
    QCOMPARE(editor->toPlainText(), QStringLiteral("Edited Note 1 v2"));
}

void TestSessionWiring::invalidateAndClearSession() {
    MainWindow window;
    DatabaseWorker worker;
    window.bindDatabaseWorker(&worker);

    SessionController* session = window.sessionController();
    NoteEditor* editor = window.noteEditor();
    NodeTreeModel* model = window.nodeTreeModel();
    QTreeView* treeView = window.sidebarTreeView();

    emit worker.treeNodesUpdated(makeSampleNodes(), std::nullopt);
    QTRY_VERIFY(model->indexForNodeId(1).isValid());
    treeView->setCurrentIndex(model->indexForNodeId(1));
    emit worker.nodeContentLoaded(1,
                                  NodeContent{.nodeId = 1,
                                              .html = QStringLiteral("<p>Active Note</p>"),
                                              .plainText = QStringLiteral("Active Note")},
                                  QString{});
    QTRY_COMPARE(editor->toPlainText(), QStringLiteral("Active Note"));
    QVERIFY(session->cache().contains(1));

    // Confirming move-to-trash invalidates cache and clears active editor content.
    window.setConfirmationCallback([](const QString&, const QString&, bool) { return true; });
    auto menu = window.createSidebarContextMenu(model->indexForNodeId(1));
    QVERIFY(menu != nullptr);
    QAction* trashAction = nullptr;
    for (QAction* action : menu->actions()) {
        if (action->text().contains(QStringLiteral("Trash"), Qt::CaseInsensitive)) {
            trashAction = action;
            break;
        }
    }
    QVERIFY(trashAction != nullptr);
    trashAction->trigger();

    QVERIFY(!session->cache().contains(1));
    QVERIFY(!session->activeNodeId().has_value());
    QVERIFY(editor->toPlainText().isEmpty());

    // Load node 2, then unbind worker (simulates closing/switching database).
    treeView->setCurrentIndex(model->indexForNodeId(2));
    emit worker.nodeContentLoaded(2,
                                  NodeContent{.nodeId = 2,
                                              .html = QStringLiteral("<p>DB A Note</p>"),
                                              .plainText = QStringLiteral("DB A Note")},
                                  QString{});
    QTRY_COMPARE(editor->toPlainText(), QStringLiteral("DB A Note"));

    window.bindDatabaseWorker(nullptr);
    QVERIFY(!session->activeNodeId().has_value());
    QCOMPARE(session->cache().size(), std::size_t{0});
    QVERIFY(editor->toPlainText().isEmpty());
}

void TestSessionWiring::minimizeAndRestoreHibernationHooks() {
    MainWindow window;
    DatabaseWorker worker;
    window.bindDatabaseWorker(&worker);

    SessionController* session = window.sessionController();
    NoteEditor* editor = window.noteEditor();
    NodeTreeModel* model = window.nodeTreeModel();
    QTreeView* treeView = window.sidebarTreeView();

    QVERIFY(QObject::disconnect(session, &SessionController::requestSaveNodeContent, &worker,
                                &DatabaseWorker::saveNodeContent));
    QVERIFY(QObject::disconnect(session, &SessionController::requestReleaseMemory, &worker,
                                &DatabaseWorker::releaseMemory));

    QSignalSpy saveSpy(session, &SessionController::requestSaveNodeContent);
    QSignalSpy releaseSpy(session, &SessionController::requestReleaseMemory);

    emit worker.treeNodesUpdated(makeSampleNodes(), std::nullopt);
    QTRY_VERIFY(model->indexForNodeId(1).isValid());
    treeView->setCurrentIndex(model->indexForNodeId(1));
    emit worker.nodeContentLoaded(1,
                                  NodeContent{.nodeId = 1,
                                              .html = QStringLiteral("<p>Cached</p>"),
                                              .plainText = QStringLiteral("Cached")},
                                  QString{});
    QTRY_COMPARE(editor->toPlainText(), QStringLiteral("Cached"));
    QVERIFY(session->isAutoSaveTimerActive());
    QVERIFY(session->cache().contains(1));

    // Minimize while clean: pauses timer, requests releaseMemory, preserves cache (NFR-17).
    window.setWindowState(Qt::WindowMinimized);
    QWindowStateChangeEvent cleanMinEvent(Qt::WindowNoState);
    QApplication::sendEvent(&window, &cleanMinEvent);
    QVERIFY(session->isMinimized());
    QVERIFY(!session->isAutoSaveTimerActive());
    QCOMPARE(releaseSpy.count(), 1);
    QVERIFY(session->cache().contains(1));

    // Restore: resumes timer.
    window.setWindowState(Qt::WindowNoState);
    QWindowStateChangeEvent cleanRestoreEvent(Qt::WindowMinimized);
    QApplication::sendEvent(&window, &cleanRestoreEvent);
    QVERIFY(!session->isMinimized());
    QVERIFY(session->isAutoSaveTimerActive());

    // Edit so node is dirty, then minimize again -> preventive flush + releaseMemory.
    editor->setPlainText(QStringLiteral("Dirty before minimize"));
    QVERIFY(session->isDirty());

    window.setWindowState(Qt::WindowMinimized);
    QWindowStateChangeEvent minimizeEvent(Qt::WindowNoState);
    QApplication::sendEvent(&window, &minimizeEvent);

    QVERIFY(session->isMinimized());
    QVERIFY(!session->isAutoSaveTimerActive());
    QCOMPARE(saveSpy.count(), 1);
    QCOMPARE(releaseSpy.count(), 2);

    emit worker.nodeSaved(1, true, QString{});
    QTRY_VERIFY(!session->isSaveInFlight());
    QVERIFY(session->cache().contains(1));

    // Minimized -> Normal: resume timer.
    window.setWindowState(Qt::WindowNoState);
    QWindowStateChangeEvent restoreEvent(Qt::WindowMinimized);
    QApplication::sendEvent(&window, &restoreEvent);

    QVERIFY(!session->isMinimized());
    QVERIFY(session->isAutoSaveTimerActive());

    // Normal -> Maximized should not re-trigger minimized/restore side effects.
    const qsizetype releaseCountBefore = releaseSpy.count();
    window.setWindowState(Qt::WindowMaximized);
    QWindowStateChangeEvent maximizeEvent(Qt::WindowNoState);
    QApplication::sendEvent(&window, &maximizeEvent);

    QVERIFY(!session->isMinimized());
    QCOMPARE(releaseSpy.count(), releaseCountBefore);
}

void TestSessionWiring::closeEventFlushesPendingChanges() {
    MainWindow window;
    DatabaseWorker worker;
    window.bindDatabaseWorker(&worker);

    SessionController* session = window.sessionController();
    NoteEditor* editor = window.noteEditor();
    NodeTreeModel* model = window.nodeTreeModel();
    QTreeView* treeView = window.sidebarTreeView();

    QVERIFY(QObject::disconnect(session, &SessionController::requestSaveNodeContent, &worker,
                                &DatabaseWorker::saveNodeContent));

    QSignalSpy saveSpy(session, &SessionController::requestSaveNodeContent);

    emit worker.treeNodesUpdated(makeSampleNodes(), std::nullopt);
    QTRY_VERIFY(model->indexForNodeId(1).isValid());
    treeView->setCurrentIndex(model->indexForNodeId(1));
    emit worker.nodeContentLoaded(1,
                                  NodeContent{.nodeId = 1,
                                              .html = QStringLiteral("<p>Initial</p>"),
                                              .plainText = QStringLiteral("Initial")},
                                  QString{});
    QTRY_COMPARE(editor->toPlainText(), QStringLiteral("Initial"));

    editor->setPlainText(QStringLiteral("Unsaved on close"));
    QVERIFY(session->isDirty());

    // Complete the in-flight save from the nested closeEvent loop.
    QTimer::singleShot(10, &window, [&worker, session]() {
        if (session->isSaveInFlight()) {
            emit worker.nodeSaved(1, true, QString{});
        }
    });

    QElapsedTimer elapsed;
    elapsed.start();
    QCloseEvent closeEvent;
    QApplication::sendEvent(&window, &closeEvent);

    QVERIFY(closeEvent.isAccepted());
    QCOMPARE(saveSpy.count(), 1);
    QCOMPARE(saveSpy.at(0).at(0).value<ste::NodeId>(), 1);
    QCOMPARE(saveSpy.at(0).at(2).toString(), QStringLiteral("Unsaved on close"));
    QVERIFY(!session->isSaveInFlight());
    QVERIFY(!session->isDirty());
    QVERIFY(elapsed.elapsed() < 1500);
}

void TestSessionWiring::saveErrorUpdatesToolbarIndicator() {
    MainWindow window;
    DatabaseWorker worker;
    window.bindDatabaseWorker(&worker);

    SessionController* session = window.sessionController();
    NoteEditor* editor = window.noteEditor();
    MainToolbar* toolbar = window.mainToolbar();
    NodeTreeModel* model = window.nodeTreeModel();
    QTreeView* treeView = window.sidebarTreeView();

    QSignalSpy errorSpy(session, &SessionController::saveFailed);

    emit worker.treeNodesUpdated(makeSampleNodes(), std::nullopt);
    QTRY_VERIFY(model->indexForNodeId(1).isValid());
    treeView->setCurrentIndex(model->indexForNodeId(1));
    emit worker.nodeContentLoaded(1,
                                  NodeContent{.nodeId = 1,
                                              .html = QStringLiteral("<p>Note</p>"),
                                              .plainText = QStringLiteral("Note")},
                                  QString{});
    QTRY_COMPARE(editor->toPlainText(), QStringLiteral("Note"));

    editor->setPlainText(QStringLiteral("Will fail to save"));
    QVERIFY(session->flushNow());
    QVERIFY(session->isSaveInFlight());

    emit worker.nodeSaved(1, false, QStringLiteral("Disk full"));
    QTRY_COMPARE(errorSpy.count(), 1);
    QCOMPARE(toolbar->saveStatusLabel()->text(), QStringLiteral("Save error"));
    QVERIFY(toolbar->saveStatusLabel()->toolTip().contains(QStringLiteral("Disk full")));
}

QTEST_MAIN(TestSessionWiring)
#include "test_session_wiring.moc"
