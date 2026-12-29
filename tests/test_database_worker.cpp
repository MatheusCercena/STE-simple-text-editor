#include "persistence/DatabaseRepository.h"
#include "persistence/DatabaseWorker.h"
#include "persistence/SqliteConnection.h"
#include "utils/SecureBuffer.h"

#include <QDateTime>
#include <QMetaObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <memory>
#include <string_view>
#include <vector>

namespace {

std::shared_ptr<ste::SecureBuffer> makePassphrase(std::string_view text) {
    auto buf = std::make_shared<ste::SecureBuffer>(text.size());
    buf->assign(text);
    return buf;
}

} // namespace

class TestDatabaseWorker : public QObject {
    Q_OBJECT

private slots:
    void openWipesPassphraseAndPurgesExpiredTrash();
    void trashRetentionZeroOrNegativeDisablesAutoPurge();
    void wrongPassphraseEmitsErrorAndWipesBuffer();
    void saveFetchImagesSearchAndReleaseMemory();
    void treeAndTrashMutationsRoundTrip();
    void operationsOnClosedDatabaseFailGracefully();
};

void TestDatabaseWorker::openWipesPassphraseAndPurgesExpiredTrash() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString dbPath = tempDir.filePath(QStringLiteral("vault.db"));

    // Seed database with 2 active nodes and 1 expired trashed node (40 days old).
    {
        ste::SqliteConnection conn;
        auto pass = makePassphrase("testpass1234");
        QVERIFY(conn.open(dbPath, *pass).ok());
        ste::DatabaseRepository repo(conn);
        QVERIFY(repo.initializeSchema().ok());
        QVERIFY(repo.createNode(std::nullopt, 0, QStringLiteral("Alpha")).ok());
        QVERIFY(repo.createNode(std::nullopt, 1, QStringLiteral("Beta")).ok());
        auto trashed = repo.createNode(std::nullopt, 2, QStringLiteral("Old Trash"));
        QVERIFY(trashed.ok());
        const std::int64_t fortyDaysAgo = QDateTime::currentSecsSinceEpoch() - (40 * 86400);
        QVERIFY(repo.moveToTrash(*trashed.value, fortyDaysAgo).ok());
        conn.close();
    }

    QThread workerThread;
    ste::DatabaseWorker worker;
    worker.moveToThread(&workerThread);
    workerThread.start();

    QSignalSpy openedSpy(&worker, &ste::DatabaseWorker::databaseOpened);
    auto pass = makePassphrase("testpass1234");

    QVERIFY(QMetaObject::invokeMethod(
        &worker, "openDatabase", Qt::QueuedConnection, Q_ARG(QString, dbPath),
        Q_ARG(std::shared_ptr<ste::SecureBuffer>, pass), Q_ARG(int, 30)));
    QVERIFY(openedSpy.wait(5000));
    QCOMPARE(openedSpy.count(), 1);
    QCOMPARE(openedSpy.at(0).at(0).toBool(), true);
    QVERIFY(openedSpy.at(0).at(1).toString().isEmpty());

    const auto nodes = openedSpy.at(0).at(2).value<std::vector<ste::NodeMeta>>();
    QCOMPARE(nodes.size(), std::size_t{2});
    QVERIFY(pass->view().empty());

    QVERIFY(QMetaObject::invokeMethod(&worker, "closeDatabase", Qt::BlockingQueuedConnection,
                                      Q_ARG(bool, false), Q_ARG(int, 2),
                                      Q_ARG(QString, QString{})));

    workerThread.quit();
    QVERIFY(workerThread.wait(5000));

    // Confirm expired trash was purged.
    {
        ste::SqliteConnection conn;
        auto verifyPass = makePassphrase("testpass1234");
        QVERIFY(conn.open(dbPath, *verifyPass).ok());
        ste::DatabaseRepository repo(conn);
        auto trashRes = repo.loadTrashNodes();
        QVERIFY(trashRes.ok());
        QVERIFY(trashRes.value->empty());
        conn.close();
    }
}

void TestDatabaseWorker::trashRetentionZeroOrNegativeDisablesAutoPurge() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString dbPath = tempDir.filePath(QStringLiteral("vault_infinite.db"));

    {
        ste::SqliteConnection conn;
        auto pass = makePassphrase("pass4321");
        QVERIFY(conn.open(dbPath, *pass).ok());
        ste::DatabaseRepository repo(conn);
        QVERIFY(repo.initializeSchema().ok());
        auto trashed = repo.createNode(std::nullopt, 0, QStringLiteral("Keep In Trash"));
        QVERIFY(trashed.ok());
        const std::int64_t ninetyDaysAgo = QDateTime::currentSecsSinceEpoch() - (90 * 86400);
        QVERIFY(repo.moveToTrash(*trashed.value, ninetyDaysAgo).ok());
        conn.close();
    }

    QThread workerThread;
    ste::DatabaseWorker worker;
    worker.moveToThread(&workerThread);
    workerThread.start();

    for (const int retention : {0, -7}) {
        QSignalSpy openedSpy(&worker, &ste::DatabaseWorker::databaseOpened);
        auto pass = makePassphrase("pass4321");
        QVERIFY(QMetaObject::invokeMethod(
            &worker, "openDatabase", Qt::QueuedConnection, Q_ARG(QString, dbPath),
            Q_ARG(std::shared_ptr<ste::SecureBuffer>, pass), Q_ARG(int, retention)));
        QVERIFY(openedSpy.wait(5000));
        QCOMPARE(openedSpy.at(0).at(0).toBool(), true);

        QVERIFY(QMetaObject::invokeMethod(&worker, "closeDatabase", Qt::BlockingQueuedConnection,
                                          Q_ARG(bool, false), Q_ARG(int, 0),
                                          Q_ARG(QString, QString{})));
    }

    workerThread.quit();
    QVERIFY(workerThread.wait(5000));

    // Confirm trashed item was NOT purged.
    {
        ste::SqliteConnection conn;
        auto verifyPass = makePassphrase("pass4321");
        QVERIFY(conn.open(dbPath, *verifyPass).ok());
        ste::DatabaseRepository repo(conn);
        auto trashRes = repo.loadTrashNodes();
        QVERIFY(trashRes.ok());
        QCOMPARE(trashRes.value->size(), std::size_t{1});
        conn.close();
    }
}

void TestDatabaseWorker::wrongPassphraseEmitsErrorAndWipesBuffer() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString dbPath = tempDir.filePath(QStringLiteral("vault_wrong.db"));

    {
        ste::SqliteConnection conn;
        auto pass = makePassphrase("correctpass");
        QVERIFY(conn.open(dbPath, *pass).ok());
        ste::DatabaseRepository repo(conn);
        QVERIFY(repo.initializeSchema().ok());
        conn.close();
    }

    QThread workerThread;
    ste::DatabaseWorker worker;
    worker.moveToThread(&workerThread);
    workerThread.start();

    QSignalSpy openedSpy(&worker, &ste::DatabaseWorker::databaseOpened);
    auto wrongPass = makePassphrase("wrongpass");
    QVERIFY(QMetaObject::invokeMethod(
        &worker, "openDatabase", Qt::QueuedConnection, Q_ARG(QString, dbPath),
        Q_ARG(std::shared_ptr<ste::SecureBuffer>, wrongPass), Q_ARG(int, 30)));
    QVERIFY(openedSpy.wait(5000));
    QCOMPARE(openedSpy.count(), 1);
    QCOMPARE(openedSpy.at(0).at(0).toBool(), false);
    QVERIFY(!openedSpy.at(0).at(1).toString().isEmpty());
    QVERIFY(wrongPass->view().empty());

    workerThread.quit();
    QVERIFY(workerThread.wait(5000));
}

void TestDatabaseWorker::saveFetchImagesSearchAndReleaseMemory() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString dbPath = tempDir.filePath(QStringLiteral("vault_ops.db"));

    ste::NodeId nodeId = 0;
    {
        ste::SqliteConnection conn;
        auto pass = makePassphrase("opskey99");
        QVERIFY(conn.open(dbPath, *pass).ok());
        ste::DatabaseRepository repo(conn);
        QVERIFY(repo.initializeSchema().ok());
        auto created = repo.createNode(std::nullopt, 0, QStringLiteral("Physics Notes"));
        QVERIFY(created.ok());
        nodeId = *created.value;
        conn.close();
    }

    QThread workerThread;
    ste::DatabaseWorker worker;
    worker.moveToThread(&workerThread);
    workerThread.start();

    // Open DB
    {
        QSignalSpy openedSpy(&worker, &ste::DatabaseWorker::databaseOpened);
        auto pass = makePassphrase("opskey99");
        QVERIFY(QMetaObject::invokeMethod(
            &worker, "openDatabase", Qt::QueuedConnection, Q_ARG(QString, dbPath),
            Q_ARG(std::shared_ptr<ste::SecureBuffer>, pass), Q_ARG(int, 30)));
        QVERIFY(openedSpy.wait(5000));
        QCOMPARE(openedSpy.at(0).at(0).toBool(), true);
    }

    // Store image
    ste::EncodedImage img;
    img.webpBlob = QByteArrayLiteral("RIFF\x00\x00\x00\x00WEBPfake");
    img.sha256 = QByteArray(32, '\x2a');
    img.width = 640;
    img.height = 480;

    ste::ImageId storedImageId = 0;
    {
        QSignalSpy imageSpy(&worker, &ste::DatabaseWorker::imageStored);
        QVERIFY(QMetaObject::invokeMethod(&worker, "storeImageAsync", Qt::QueuedConnection,
                                          Q_ARG(ste::NodeId, nodeId), Q_ARG(int, 77),
                                          Q_ARG(ste::EncodedImage, img), Q_ARG(bool, true)));
        QVERIFY(imageSpy.wait(5000));
        QCOMPARE(imageSpy.at(0).at(0).value<ste::NodeId>(), nodeId);
        QCOMPARE(imageSpy.at(0).at(1).toInt(), 77);
        storedImageId = imageSpy.at(0).at(2).value<ste::ImageId>();
        QVERIFY(storedImageId > 0);
        QVERIFY(imageSpy.at(0).at(3).toString().isEmpty());
    }

    // Fetch image BLOB
    {
        QSignalSpy blobSpy(&worker, &ste::DatabaseWorker::imageBlobLoaded);
        QVERIFY(QMetaObject::invokeMethod(&worker, "fetchImageBlob", Qt::QueuedConnection,
                                          Q_ARG(ste::ImageId, storedImageId)));
        QVERIFY(blobSpy.wait(5000));
        QCOMPARE(blobSpy.at(0).at(0).value<ste::ImageId>(), storedImageId);
        QCOMPARE(blobSpy.at(0).at(1).toByteArray(), img.webpBlob);
    }

    // Save node content + image refs
    const QString html = QStringLiteral("<p>Quantum entanglement note</p>");
    const QString plain = QStringLiteral("Quantum entanglement note");
    {
        QSignalSpy savedSpy(&worker, &ste::DatabaseWorker::nodeSaved);
        const std::vector<ste::ImageId> refs{storedImageId};
        QVERIFY(QMetaObject::invokeMethod(
            &worker, "saveNodeContent", Qt::QueuedConnection, Q_ARG(ste::NodeId, nodeId),
            Q_ARG(QString, html), Q_ARG(QString, plain), Q_ARG(std::vector<ste::ImageId>, refs)));
        QVERIFY(savedSpy.wait(5000));
        QCOMPARE(savedSpy.at(0).at(0).value<ste::NodeId>(), nodeId);
        QCOMPARE(savedSpy.at(0).at(1).toBool(), true);
        QVERIFY(savedSpy.at(0).at(2).toString().isEmpty());
    }

    // Fetch node content
    {
        QSignalSpy loadedSpy(&worker, &ste::DatabaseWorker::nodeContentLoaded);
        QVERIFY(QMetaObject::invokeMethod(&worker, "fetchNodeContent", Qt::QueuedConnection,
                                          Q_ARG(ste::NodeId, nodeId)));
        QVERIFY(loadedSpy.wait(5000));
        QCOMPARE(loadedSpy.at(0).at(0).value<ste::NodeId>(), nodeId);
        const auto content = loadedSpy.at(0).at(1).value<ste::NodeContent>();
        QCOMPARE(content.html, html);
        QCOMPARE(content.plainText, plain);
        QVERIFY(loadedSpy.at(0).at(2).toString().isEmpty());
    }

    // Global search (FTS5)
    {
        QSignalSpy searchSpy(&worker, &ste::DatabaseWorker::searchResultsReady);
        QVERIFY(QMetaObject::invokeMethod(&worker, "searchGlobal", Qt::QueuedConnection,
                                          Q_ARG(QString, QStringLiteral("entanglement"))));
        QVERIFY(searchSpy.wait(5000));
        const auto hits = searchSpy.at(0).at(0).value<std::vector<ste::SearchHit>>();
        QCOMPARE(hits.size(), std::size_t{1});
        QCOMPARE(hits.at(0).nodeId, nodeId);
    }

    // Release memory and close cleanly
    QVERIFY(QMetaObject::invokeMethod(&worker, "releaseMemory", Qt::BlockingQueuedConnection));
    QVERIFY(QMetaObject::invokeMethod(&worker, "closeDatabase", Qt::BlockingQueuedConnection,
                                      Q_ARG(bool, true), Q_ARG(int, 2),
                                      Q_ARG(QString, tempDir.path())));

    workerThread.quit();
    QVERIFY(workerThread.wait(5000));
}

void TestDatabaseWorker::treeAndTrashMutationsRoundTrip() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString dbPath = tempDir.filePath(QStringLiteral("vault_tree.db"));

    QThread workerThread;
    ste::DatabaseWorker worker;
    worker.moveToThread(&workerThread);
    workerThread.start();

    // Open DB
    {
        QSignalSpy openedSpy(&worker, &ste::DatabaseWorker::databaseOpened);
        auto pass = makePassphrase("treekey99");
        QVERIFY(QMetaObject::invokeMethod(
            &worker, "openDatabase", Qt::QueuedConnection, Q_ARG(QString, dbPath),
            Q_ARG(std::shared_ptr<ste::SecureBuffer>, pass), Q_ARG(int, 30)));
        QVERIFY(openedSpy.wait(5000));
        QCOMPARE(openedSpy.at(0).at(0).toBool(), true);
    }

    QSignalSpy treeSpy(&worker, &ste::DatabaseWorker::treeNodesUpdated);
    QSignalSpy trashSpy(&worker, &ste::DatabaseWorker::trashNodesLoaded);
    QSignalSpy errSpy(&worker, &ste::DatabaseWorker::operationFailed);

    // Create root node
    ste::NodeId rootId = 0;
    {
        QVERIFY(QMetaObject::invokeMethod(&worker, "createNode", Qt::QueuedConnection,
                                          Q_ARG(std::optional<ste::NodeId>, std::nullopt),
                                          Q_ARG(int, 0), Q_ARG(QString, QStringLiteral("Root"))));
        QVERIFY(treeSpy.wait(5000));
        const auto nodes = treeSpy.at(0).at(0).value<std::vector<ste::NodeMeta>>();
        const auto focusId = treeSpy.at(0).at(1).value<std::optional<ste::NodeId>>();
        QCOMPARE(nodes.size(), std::size_t{1});
        QVERIFY(focusId.has_value());
        rootId = *focusId;
        treeSpy.clear();
    }

    // Create child node
    ste::NodeId childId = 0;
    {
        QVERIFY(QMetaObject::invokeMethod(&worker, "createNode", Qt::QueuedConnection,
                                          Q_ARG(std::optional<ste::NodeId>, rootId), Q_ARG(int, 0),
                                          Q_ARG(QString, QStringLiteral("Child"))));
        QVERIFY(treeSpy.wait(5000));
        const auto nodes = treeSpy.at(0).at(0).value<std::vector<ste::NodeMeta>>();
        const auto focusId = treeSpy.at(0).at(1).value<std::optional<ste::NodeId>>();
        QCOMPARE(nodes.size(), std::size_t{2});
        QVERIFY(focusId.has_value());
        childId = *focusId;
        treeSpy.clear();
    }

    // Rename child
    {
        QVERIFY(QMetaObject::invokeMethod(&worker, "renameNode", Qt::QueuedConnection,
                                          Q_ARG(ste::NodeId, childId),
                                          Q_ARG(QString, QStringLiteral("Child Renamed"))));
        QVERIFY(treeSpy.wait(5000));
        const auto nodes = treeSpy.at(0).at(0).value<std::vector<ste::NodeMeta>>();
        QVERIFY(!treeSpy.at(0).at(1).value<std::optional<ste::NodeId>>().has_value());
        bool foundRenamed = false;
        for (const auto& n : nodes) {
            if (n.id == childId && n.title == QStringLiteral("Child Renamed")) {
                foundRenamed = true;
            }
        }
        QVERIFY(foundRenamed);
        treeSpy.clear();
    }

    // Move child to root
    {
        QVERIFY(QMetaObject::invokeMethod(
            &worker, "moveNode", Qt::QueuedConnection, Q_ARG(ste::NodeId, childId),
            Q_ARG(std::optional<ste::NodeId>, std::nullopt), Q_ARG(int, 1)));
        QVERIFY(treeSpy.wait(5000));
        const auto nodes = treeSpy.at(0).at(0).value<std::vector<ste::NodeMeta>>();
        bool movedToRoot = false;
        for (const auto& n : nodes) {
            if (n.id == childId && !n.parentId.has_value()) {
                movedToRoot = true;
            }
        }
        QVERIFY(movedToRoot);
        treeSpy.clear();
    }

    // Duplicate root
    ste::NodeId dupId = 0;
    {
        QVERIFY(QMetaObject::invokeMethod(&worker, "duplicateNode", Qt::QueuedConnection,
                                          Q_ARG(ste::NodeId, rootId)));
        QVERIFY(treeSpy.wait(5000));
        const auto nodes = treeSpy.at(0).at(0).value<std::vector<ste::NodeMeta>>();
        const auto focusId = treeSpy.at(0).at(1).value<std::optional<ste::NodeId>>();
        QCOMPARE(nodes.size(), std::size_t{3});
        QVERIFY(focusId.has_value());
        dupId = *focusId;
        treeSpy.clear();
    }

    // Move duplicate and child under it into trash (verify cascade emptyTrash later)
    {
        QVERIFY(QMetaObject::invokeMethod(&worker, "moveNode", Qt::QueuedConnection,
                                          Q_ARG(ste::NodeId, childId),
                                          Q_ARG(std::optional<ste::NodeId>, dupId), Q_ARG(int, 0)));
        QVERIFY(treeSpy.wait(5000));
        treeSpy.clear();

        QVERIFY(QMetaObject::invokeMethod(&worker, "moveToTrash", Qt::QueuedConnection,
                                          Q_ARG(ste::NodeId, dupId)));
        QVERIFY(trashSpy.wait(5000));
        QCOMPARE(treeSpy.count(), 1);
        QCOMPARE(treeSpy.at(0).at(0).value<std::vector<ste::NodeMeta>>().size(), std::size_t{1});
        QCOMPARE(trashSpy.at(0).at(0).value<std::vector<ste::NodeMeta>>().size(), std::size_t{2});
        treeSpy.clear();
        trashSpy.clear();
    }

    // Fetch trash nodes
    {
        QVERIFY(QMetaObject::invokeMethod(&worker, "fetchTrashNodes", Qt::QueuedConnection));
        QVERIFY(trashSpy.wait(5000));
        QCOMPARE(trashSpy.at(0).at(0).value<std::vector<ste::NodeMeta>>().size(), std::size_t{2});
        trashSpy.clear();
    }

    // Restore duplicate subtree
    {
        QVERIFY(QMetaObject::invokeMethod(&worker, "restoreFromTrash", Qt::QueuedConnection,
                                          Q_ARG(ste::NodeId, dupId)));
        QVERIFY(trashSpy.wait(5000));
        QCOMPARE(treeSpy.count(), 1);
        QCOMPARE(treeSpy.at(0).at(0).value<std::vector<ste::NodeMeta>>().size(), std::size_t{3});
        QCOMPARE(treeSpy.at(0).at(1).value<std::optional<ste::NodeId>>(),
                 std::optional<ste::NodeId>{dupId});
        QVERIFY(trashSpy.at(0).at(0).value<std::vector<ste::NodeMeta>>().empty());
        treeSpy.clear();
        trashSpy.clear();
    }

    // Delete root permanently
    {
        QVERIFY(QMetaObject::invokeMethod(&worker, "deletePermanently", Qt::QueuedConnection,
                                          Q_ARG(ste::NodeId, rootId)));
        QVERIFY(trashSpy.wait(5000));
        QCOMPARE(treeSpy.count(), 1);
        QCOMPARE(treeSpy.at(0).at(0).value<std::vector<ste::NodeMeta>>().size(), std::size_t{2});
        treeSpy.clear();
        trashSpy.clear();
    }

    // Move remaining subtree (dupId + childId) to trash and emptyTrash
    {
        QVERIFY(QMetaObject::invokeMethod(&worker, "moveToTrash", Qt::QueuedConnection,
                                          Q_ARG(ste::NodeId, dupId)));
        QVERIFY(trashSpy.wait(5000));
        QCOMPARE(trashSpy.at(0).at(0).value<std::vector<ste::NodeMeta>>().size(), std::size_t{2});
        treeSpy.clear();
        trashSpy.clear();

        QVERIFY(QMetaObject::invokeMethod(&worker, "emptyTrash", Qt::QueuedConnection));
        QVERIFY(trashSpy.wait(5000));
        QVERIFY(trashSpy.at(0).at(0).value<std::vector<ste::NodeMeta>>().empty());
    }

    QCOMPARE(errSpy.count(), 0);

    // Invalid operation emits operationFailed
    {
        QVERIFY(QMetaObject::invokeMethod(&worker, "renameNode", Qt::QueuedConnection,
                                          Q_ARG(ste::NodeId, 99999),
                                          Q_ARG(QString, QStringLiteral("Ghost"))));
        QVERIFY(errSpy.wait(5000));
        QCOMPARE(errSpy.at(0).at(0).toString(), QStringLiteral("renameNode"));
        QVERIFY(!errSpy.at(0).at(1).toString().isEmpty());
    }

    QVERIFY(QMetaObject::invokeMethod(&worker, "closeDatabase", Qt::BlockingQueuedConnection,
                                      Q_ARG(bool, false), Q_ARG(int, 0),
                                      Q_ARG(QString, QString{})));
    workerThread.quit();
    QVERIFY(workerThread.wait(5000));
}

void TestDatabaseWorker::operationsOnClosedDatabaseFailGracefully() {
    ste::DatabaseWorker worker;

    QSignalSpy contentSpy(&worker, &ste::DatabaseWorker::nodeContentLoaded);
    QSignalSpy savedSpy(&worker, &ste::DatabaseWorker::nodeSaved);
    QSignalSpy imageSpy(&worker, &ste::DatabaseWorker::imageStored);
    QSignalSpy blobSpy(&worker, &ste::DatabaseWorker::imageBlobLoaded);
    QSignalSpy searchSpy(&worker, &ste::DatabaseWorker::searchResultsReady);
    QSignalSpy errorSpy(&worker, &ste::DatabaseWorker::operationFailed);

    worker.fetchNodeContent(1);
    worker.saveNodeContent(1, QStringLiteral("<p>x</p>"), QStringLiteral("x"), {});
    worker.storeImageAsync(1, 1, ste::EncodedImage{}, true);
    worker.fetchImageBlob(1);
    worker.searchGlobal(QStringLiteral("test"));
    worker.createNode(std::nullopt, 0, QStringLiteral("A"));
    worker.renameNode(1, QStringLiteral("B"));
    worker.moveNode(1, std::nullopt, 0);
    worker.duplicateNode(1);
    worker.moveToTrash(1);
    worker.fetchTrashNodes();
    worker.restoreFromTrash(1);
    worker.deletePermanently(1);
    worker.emptyTrash();
    worker.releaseMemory();
    worker.closeDatabase(false, 0, QString{});

    QCOMPARE(contentSpy.count(), 1);
    QVERIFY(!contentSpy.at(0).at(2).toString().isEmpty());

    QCOMPARE(savedSpy.count(), 1);
    QCOMPARE(savedSpy.at(0).at(1).toBool(), false);
    QVERIFY(!savedSpy.at(0).at(2).toString().isEmpty());

    QCOMPARE(imageSpy.count(), 1);
    QCOMPARE(imageSpy.at(0).at(2).value<ste::ImageId>(), ste::ImageId{0});
    QVERIFY(!imageSpy.at(0).at(3).toString().isEmpty());

    QCOMPARE(blobSpy.count(), 1);
    QVERIFY(blobSpy.at(0).at(1).toByteArray().isEmpty());

    QCOMPARE(searchSpy.count(), 1);
    QVERIFY(searchSpy.at(0).at(0).value<std::vector<ste::SearchHit>>().empty());

    QCOMPARE(errorSpy.count(), 9);
}

QTEST_GUILESS_MAIN(TestDatabaseWorker)
#include "test_database_worker.moc"
