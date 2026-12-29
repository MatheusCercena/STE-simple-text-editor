#include "app/SessionController.h"
#include "persistence/DatabaseWorker.h"
#include "utils/SecureBuffer.h"

#include <QDir>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <memory>

class TestSessionController : public QObject {
    Q_OBJECT

private slots:
    void cacheHitVsWorkerFetch() {
        ste::SessionController controller(nullptr, nullptr, 60'000);
        QSignalSpy fetchSpy(&controller, &ste::SessionController::requestFetchNodeContent);
        QSignalSpy readySpy(&controller, &ste::SessionController::noteContentReady);

        // First selection of node 1 -> cache miss -> requests worker fetch.
        controller.selectNode(1);
        QCOMPARE(controller.activeNodeId(), std::optional<ste::NodeId>{1});
        QCOMPARE(fetchSpy.count(), 1);
        QCOMPARE(fetchSpy.at(0).at(0).value<ste::NodeId>(), ste::NodeId{1});
        QCOMPARE(readySpy.count(), 0);

        ste::NodeContent content1{1, QStringLiteral("<p>One</p>"), QStringLiteral("One")};
        controller.onNodeContentLoaded(1, content1, QString{});
        QCOMPARE(readySpy.count(), 1);
        QCOMPARE(readySpy.at(0).at(0).value<ste::NodeId>(), ste::NodeId{1});
        QCOMPARE(readySpy.at(0).at(1).value<ste::NodeContent>().html, QStringLiteral("<p>One</p>"));
        QVERIFY(controller.cache().contains(1));

        // Switch to node 2 -> cache miss.
        controller.selectNode(2);
        QCOMPARE(fetchSpy.count(), 2);
        ste::NodeContent content2{2, QStringLiteral("<p>Two</p>"), QStringLiteral("Two")};
        controller.onNodeContentLoaded(2, content2, QString{});
        QCOMPARE(readySpy.count(), 2);

        // Switch back to node 1 -> cache hit, no new worker fetch.
        controller.selectNode(1);
        QCOMPARE(fetchSpy.count(), 2);
        QCOMPARE(readySpy.count(), 3);
        QCOMPARE(readySpy.at(2).at(0).value<ste::NodeId>(), ste::NodeId{1});
        QCOMPARE(readySpy.at(2).at(1).value<ste::NodeContent>().plainText, QStringLiteral("One"));
    }

    void dirtyTrackingAndAutoSaveTimerSkipsCleanCycles() {
        ste::SessionController controller(nullptr, nullptr, 40);
        controller.setSnapshotProvider([]() {
            return ste::DocumentSnapshot{
                QStringLiteral("<p>Edited</p>"), QStringLiteral("Edited"), {}};
        });

        QSignalSpy saveSpy(&controller, &ste::SessionController::requestSaveNodeContent);
        QSignalSpy statusSpy(&controller, &ste::SessionController::statusChanged);

        controller.selectNode(10);
        controller.onNodeContentLoaded(
            10, ste::NodeContent{10, QStringLiteral("<p>Init</p>"), QStringLiteral("Init")},
            QString{});
        QVERIFY(!controller.isDirty());
        QVERIFY(controller.isAutoSaveTimerActive());

        // Wait several timer cycles while clean: auto-save must skip them.
        QTest::qWait(130);
        QCOMPARE(saveSpy.count(), 0);

        // Mark dirty -> invalidates cache and transitions to Dirty.
        controller.markDirty();
        QVERIFY(controller.isDirty());
        QVERIFY(!controller.cache().contains(10));
        QCOMPARE(controller.saveState(), ste::SessionController::SaveState::Dirty);

        // Auto-save timer should trigger save.
        QTRY_COMPARE_WITH_TIMEOUT(saveSpy.count(), 1, 500);
        QCOMPARE(controller.saveState(), ste::SessionController::SaveState::Saving);
        QVERIFY(controller.isSaveInFlight());

        // Simulate successful worker save -> Saved with timestamp, cached again.
        controller.onNodeSaved(10, true, QString{});
        QVERIFY(!controller.isDirty());
        QVERIFY(!controller.isSaveInFlight());
        QCOMPARE(controller.saveState(), ste::SessionController::SaveState::Saved);
        QVERIFY(controller.lastSavedAt().isValid());
        QVERIFY(controller.cache().contains(10));

        // Verify FR-07 status sequence includes Dirty -> Saving -> Saved (with valid timestamp).
        QVERIFY(statusSpy.count() >= 3);
        const auto lastStatus = statusSpy.last();
        QCOMPARE(lastStatus.at(0).value<ste::SessionController::SaveState>(),
                 ste::SessionController::SaveState::Saved);
        QVERIFY(lastStatus.at(1).toDateTime().isValid());

        // Wait again while clean -> no extra save triggered.
        QTest::qWait(120);
        QCOMPARE(saveSpy.count(), 1);
    }

    void flushNowAndSaveErrorTransitions() {
        ste::SessionController controller(nullptr, nullptr, 60'000);
        controller.setSnapshotProvider([]() {
            return ste::DocumentSnapshot{
                QStringLiteral("<p>Draft</p>"), QStringLiteral("Draft"), {}};
        });

        QSignalSpy saveFailedSpy(&controller, &ste::SessionController::saveFailed);
        QSignalSpy statusSpy(&controller, &ste::SessionController::statusChanged);

        controller.selectNode(5);
        QVERIFY(!controller.flushNow()); // clean -> nothing to flush

        controller.markDirty();
        QVERIFY(controller.flushNow());
        QCOMPARE(controller.saveState(), ste::SessionController::SaveState::Saving);

        // Simulate disk failure.
        controller.onNodeSaved(5, false, QStringLiteral("SQLITE_FULL"));
        QCOMPARE(controller.saveState(), ste::SessionController::SaveState::Error);
        QCOMPARE(controller.lastError(), QStringLiteral("SQLITE_FULL"));
        QVERIFY(controller.isDirty());
        QCOMPARE(saveFailedSpy.count(), 1);
        QCOMPARE(saveFailedSpy.at(0).at(1).toString(), QStringLiteral("SQLITE_FULL"));
        QCOMPARE(statusSpy.last().at(0).value<ste::SessionController::SaveState>(),
                 ste::SessionController::SaveState::Error);
        QCOMPARE(statusSpy.last().at(2).toString(), QStringLiteral("SQLITE_FULL"));

        // Retry flush -> succeeds.
        QVERIFY(controller.flushNow());
        controller.onNodeSaved(5, true, QString{});
        QCOMPARE(controller.saveState(), ste::SessionController::SaveState::Saved);
        QVERIFY(!controller.isDirty());
    }

    void editDuringInFlightSaveStaysDirty() {
        ste::SessionController controller(nullptr, nullptr, 60'000);
        controller.setSnapshotProvider([]() {
            return ste::DocumentSnapshot{QStringLiteral("<p>V1</p>"), QStringLiteral("V1"), {}};
        });

        controller.selectNode(7);
        controller.markDirty();
        QVERIFY(controller.flushNow());

        // User keeps editing before the worker finishes writing V1.
        controller.markDirty();
        controller.onNodeSaved(7, true, QString{});

        QVERIFY(controller.isDirty());
        QCOMPARE(controller.saveState(), ste::SessionController::SaveState::Dirty);
        QVERIFY(!controller.cache().contains(7));
    }

    void minimizeAndRestoreHibernation() {
        ste::SessionController controller(nullptr, nullptr, 60'000);
        controller.setSnapshotProvider([]() {
            return ste::DocumentSnapshot{
                QStringLiteral("<p>Dirty</p>"), QStringLiteral("Dirty"), {}};
        });

        QSignalSpy saveSpy(&controller, &ste::SessionController::requestSaveNodeContent);
        QSignalSpy releaseSpy(&controller, &ste::SessionController::requestReleaseMemory);

        // Populate cache with node 1 and node 2.
        controller.selectNode(2);
        controller.onNodeContentLoaded(
            2, ste::NodeContent{2, QStringLiteral("<p>Keep</p>"), QStringLiteral("Keep")},
            QString{});
        controller.selectNode(1);
        controller.onNodeContentLoaded(
            1, ste::NodeContent{1, QStringLiteral("<p>Active</p>"), QStringLiteral("Active")},
            QString{});

        controller.markDirty();
        QVERIFY(controller.isAutoSaveTimerActive());

        // NFR-17: minimize flushes if dirty, pauses timer, releases SQLite pager memory,
        // and preserves NoteCache.
        controller.handleMinimized();
        QVERIFY(controller.isMinimized());
        QVERIFY(!controller.isAutoSaveTimerActive());
        QCOMPARE(saveSpy.count(), 1);
        QCOMPARE(releaseSpy.count(), 1);
        QVERIFY(controller.cache().contains(2));

        // Calling handleMinimized again is idempotent.
        controller.handleMinimized();
        QCOMPARE(releaseSpy.count(), 1);

        // Restore resumes the auto-save timer.
        controller.handleRestored();
        QVERIFY(!controller.isMinimized());
        QVERIFY(controller.isAutoSaveTimerActive());
    }

    void invalidateAndClearSession() {
        ste::SessionController controller(nullptr, nullptr, 60'000);
        controller.selectNode(1);
        controller.onNodeContentLoaded(
            1, ste::NodeContent{1, QStringLiteral("<p>A</p>"), QStringLiteral("A")}, QString{});
        controller.selectNode(2);
        controller.onNodeContentLoaded(
            2, ste::NodeContent{2, QStringLiteral("<p>B</p>"), QStringLiteral("B")}, QString{});

        controller.invalidateNode(2);
        QVERIFY(!controller.cache().contains(2));
        QVERIFY(!controller.activeNodeId().has_value());
        QVERIFY(controller.cache().contains(1));

        controller.clearSession();
        QCOMPARE(controller.cache().size(), std::size_t{0});
        QVERIFY(!controller.activeNodeId().has_value());
        QVERIFY(!controller.isDirty());
        QVERIFY(!controller.isAutoSaveTimerActive());
        QCOMPARE(controller.saveState(), ste::SessionController::SaveState::Clean);
    }

    void integrationWithDatabaseWorkerOnThread() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString dbPath = QDir(tempDir.path()).filePath(QStringLiteral("session_test.db"));

        QThread workerThread;
        auto* worker = new ste::DatabaseWorker();
        worker->moveToThread(&workerThread);
        connect(&workerThread, &QThread::finished, worker, &QObject::deleteLater);
        workerThread.start();

        ste::SessionController controller(worker, nullptr, 60'000);
        controller.setSnapshotProvider([]() {
            return ste::DocumentSnapshot{
                QStringLiteral("<p>Persisted</p>"), QStringLiteral("Persisted"), {}};
        });

        QSignalSpy openedSpy(worker, &ste::DatabaseWorker::databaseOpened);
        QSignalSpy treeSpy(worker, &ste::DatabaseWorker::treeNodesUpdated);
        QSignalSpy readySpy(&controller, &ste::SessionController::noteContentReady);
        QSignalSpy savedSpy(&controller, &ste::SessionController::nodeSaveCompleted);

        auto passphrase = std::make_shared<ste::SecureBuffer>();
        passphrase->assign("test-passphrase");
        QMetaObject::invokeMethod(
            worker, "openDatabase", Qt::QueuedConnection, Q_ARG(QString, dbPath),
            Q_ARG(std::shared_ptr<ste::SecureBuffer>, passphrase), Q_ARG(int, 30));
        QTRY_COMPARE_WITH_TIMEOUT(openedSpy.count(), 1, 3000);
        QVERIFY(openedSpy.at(0).at(0).toBool());

        QMetaObject::invokeMethod(worker, "createNode", Qt::QueuedConnection,
                                  Q_ARG(std::optional<ste::NodeId>, std::nullopt), Q_ARG(int, 0),
                                  Q_ARG(QString, QStringLiteral("First Note")));
        QTRY_COMPARE_WITH_TIMEOUT(treeSpy.count(), 1, 3000);
        const auto nodes = treeSpy.at(0).at(0).value<std::vector<ste::NodeMeta>>();
        QCOMPARE(nodes.size(), std::size_t{1});
        const ste::NodeId nodeId = nodes.front().id;

        // Select node -> fetches from SQLCipher worker -> emits noteContentReady.
        controller.selectNode(nodeId);
        QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, 3000);

        // Edit and flush -> persists via DatabaseWorker.
        controller.markDirty();
        QVERIFY(controller.flushNow());
        QTRY_COMPARE_WITH_TIMEOUT(savedSpy.count(), 1, 3000);
        QVERIFY(savedSpy.at(0).at(1).toBool());
        QCOMPARE(controller.saveState(), ste::SessionController::SaveState::Saved);
        QVERIFY(controller.lastSavedAt().isValid());

        // Minimize triggers releaseMemory on the worker thread without closing the DB.
        controller.handleMinimized();
        controller.handleRestored();

        // Clear cache and re-select -> reloads persisted HTML from SQLCipher.
        controller.clearSession();
        controller.selectNode(nodeId);
        QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 2, 3000);
        QCOMPARE(readySpy.at(1).at(1).value<ste::NodeContent>().html,
                 QStringLiteral("<p>Persisted</p>"));

        QMetaObject::invokeMethod(worker, "closeDatabase", Qt::BlockingQueuedConnection,
                                  Q_ARG(bool, false), Q_ARG(int, 0), Q_ARG(QString, QString{}));
        workerThread.quit();
        QVERIFY(workerThread.wait(3000));
    }
};

QTEST_MAIN(TestSessionController)
#include "test_session_controller.moc"
