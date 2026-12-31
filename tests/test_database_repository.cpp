#include "persistence/DatabaseRepository.h"
#include "persistence/SqlCipherHeader.h"
#include "persistence/SqliteConnection.h"
#include "utils/SecureBuffer.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QDir>
#include <QString>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace {

int readUserVersion(ste::SqliteConnection& conn) {
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(conn.raw(), "PRAGMA user_version;", -1, &stmt, nullptr) != SQLITE_OK) {
        return -1;
    }
    int version = -1;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        version = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return version;
}

int countRows(ste::SqliteConnection& conn, const char* sql) {
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(conn.raw(), sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return -1;
    }
    int count = -1;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        count = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return count;
}

bool containsNodeId(const std::vector<ste::NodeMeta>& nodes, ste::NodeId id) {
    return std::any_of(nodes.begin(), nodes.end(),
                       [id](const ste::NodeMeta& node) { return node.id == id; });
}

bool containsHitId(const std::vector<ste::SearchHit>& hits, ste::NodeId id) {
    return std::any_of(hits.begin(), hits.end(),
                       [id](const ste::SearchHit& hit) { return hit.nodeId == id; });
}

ste::EncodedImage makeImage(const QByteArray& bytes, int width, int height) {
    ste::EncodedImage img;
    img.webpBlob = bytes;
    img.sha256 = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
    img.width = width;
    img.height = height;
    return img;
}

struct TestDb {
    QTemporaryDir dir;
    ste::SqliteConnection conn;
    ste::DatabaseRepository repo{conn};

    bool openAndInit() {
        if (!dir.isValid()) {
            return false;
        }
        ste::SecureBuffer passphrase;
        passphrase.assign("repository-test-passphrase");
        const QString dbPath = dir.filePath(QStringLiteral("vault.db"));
        return conn.open(dbPath, passphrase).ok() && repo.initializeSchema().ok();
    }
};

} // namespace

class DatabaseRepositoryTest : public QObject {
    Q_OBJECT

private slots:
    void initializeSchemaIsIdempotent();
    void nodeCrudRenameReparentAndCycleProtection();
    void duplicateSubtreeDeepCopiesMetadataContentRefsAndFts();
    void ftsSearchHandlesDiacriticsCaseAndLifecycle();
    void trashLifecycleRestorePromotionDeleteAndPurge();
    void imageStorageDeduplicationSyncAndOrphanCleanup();
    void failsCleanlyWhenConnectionClosed();
};

void DatabaseRepositoryTest::initializeSchemaIsIdempotent() {
    TestDb db;
    QVERIFY(db.openAndInit());
    QCOMPARE(readUserVersion(db.conn), 1);

    // Calling initializeSchema again must succeed without altering user_version.
    const auto secondInit = db.repo.initializeSchema();
    QVERIFY2(secondInit.ok(), qPrintable(secondInit.error));
    QCOMPARE(readUserVersion(db.conn), 1);

    QCOMPARE(countRows(db.conn, "SELECT COUNT(*) FROM sqlite_master WHERE type='table' "
                                "AND name IN ('nodes', 'node_contents', 'node_images', "
                                "'node_image_refs', 'nodes_fts', 'vault_meta');"),
             6);
}

void DatabaseRepositoryTest::nodeCrudRenameReparentAndCycleProtection() {
    TestDb db;
    QVERIFY(db.openAndInit());

    const auto rootA = db.repo.createNode(std::nullopt, 0, QStringLiteral("Root A"));
    const auto rootB = db.repo.createNode(std::nullopt, 1, QStringLiteral("Root B"));
    QVERIFY2(rootA.ok(), qPrintable(rootA.error));
    QVERIFY2(rootB.ok(), qPrintable(rootB.error));

    const auto childA1 = db.repo.createNode(*rootA.value, 0, QStringLiteral("Child A1"));
    QVERIFY2(childA1.ok(), qPrintable(childA1.error));
    const auto grandChild = db.repo.createNode(*childA1.value, 0, QStringLiteral("Grandchild"));
    QVERIFY2(grandChild.ok(), qPrintable(grandChild.error));

    const auto active = db.repo.loadAllActiveNodes();
    QVERIFY2(active.ok(), qPrintable(active.error));
    QCOMPARE(active.value->size(), std::size_t{4});

    // Save and reload content.
    const QString html = QStringLiteral("<p>Hello <b>World</b></p>");
    const QString plain = QStringLiteral("Hello World");
    QVERIFY(db.repo.saveNodeContent(*childA1.value, html, plain).ok());

    const auto loaded = db.repo.loadNodeContent(*childA1.value);
    QVERIFY2(loaded.ok(), qPrintable(loaded.error));
    QCOMPARE(loaded.value->nodeId, *childA1.value);
    QCOMPARE(loaded.value->html, html);
    QCOMPARE(loaded.value->plainText, plain);

    // Rename node.
    QVERIFY(db.repo.renameNode(*childA1.value, QStringLiteral("Renamed Child")).ok());
    const auto afterRename = db.repo.loadAllActiveNodes();
    QVERIFY(afterRename.ok());
    const auto it =
        std::find_if(afterRename.value->begin(), afterRename.value->end(),
                     [id = *childA1.value](const ste::NodeMeta& node) { return node.id == id; });
    QVERIFY(it != afterRename.value->end());
    QCOMPARE(it->title, QStringLiteral("Renamed Child"));

    // Cycle protection: self-parent and moving ancestor under descendant must fail.
    QVERIFY(!db.repo.reparentAndReorderNode(*rootA.value, *rootA.value, 0).ok());
    QVERIFY(!db.repo.reparentAndReorderNode(*rootA.value, *grandChild.value, 0).ok());
    QVERIFY(!db.repo.reparentAndReorderNode(*childA1.value, *grandChild.value, 0).ok());

    // Valid reparent and reorder: move childA1 under rootB with sortOrder 5.
    const auto reparented = db.repo.reparentAndReorderNode(*childA1.value, *rootB.value, 5);
    QVERIFY2(reparented.ok(), qPrintable(reparented.error));

    const auto afterMove = db.repo.loadAllActiveNodes();
    QVERIFY(afterMove.ok());
    const auto movedIt =
        std::find_if(afterMove.value->begin(), afterMove.value->end(),
                     [id = *childA1.value](const ste::NodeMeta& node) { return node.id == id; });
    QVERIFY(movedIt != afterMove.value->end());
    QCOMPARE(movedIt->parentId, std::optional<ste::NodeId>(*rootB.value));
    QCOMPARE(movedIt->sortOrder, 5);

    // Promote back to root.
    QVERIFY(db.repo.reparentAndReorderNode(*childA1.value, std::nullopt, 2).ok());
}

void DatabaseRepositoryTest::duplicateSubtreeDeepCopiesMetadataContentRefsAndFts() {
    TestDb db;
    QVERIFY(db.openAndInit());

    const auto root = db.repo.createNode(std::nullopt, 0, QStringLiteral("Project"));
    QVERIFY(root.ok());
    const auto child = db.repo.createNode(*root.value, 0, QStringLiteral("Design Notes"));
    QVERIFY(child.ok());

    QVERIFY(db.repo
                .saveNodeContent(*root.value, QStringLiteral("<p>Root body</p>"),
                                 QStringLiteral("Root body"))
                .ok());
    QVERIFY(db.repo
                .saveNodeContent(*child.value, QStringLiteral("<p>UniqueKeyword</p>"),
                                 QStringLiteral("UniqueKeyword"))
                .ok());

    const auto img = makeImage(QByteArray("webp-dup-subtree"), 64, 64);
    const auto imgId = db.repo.storeImage(*child.value, img, true);
    QVERIFY(imgId.ok());

    const auto dupRoot = db.repo.duplicateSubtree(*root.value);
    QVERIFY2(dupRoot.ok(), qPrintable(dupRoot.error));
    QVERIFY(*dupRoot.value != *root.value);

    const auto active = db.repo.loadAllActiveNodes();
    QVERIFY(active.ok());
    QCOMPARE(active.value->size(), std::size_t{4});

    // Locate duplicated child.
    const auto dupChildIt =
        std::find_if(active.value->begin(), active.value->end(),
                     [dupParent = *dupRoot.value](const ste::NodeMeta& node) {
                         return node.parentId == std::optional<ste::NodeId>(dupParent);
                     });
    QVERIFY(dupChildIt != active.value->end());
    QVERIFY(dupChildIt->id != *child.value);
    QCOMPARE(dupChildIt->title, QStringLiteral("Design Notes"));

    const auto dupChildContent = db.repo.loadNodeContent(dupChildIt->id);
    QVERIFY(dupChildContent.ok());
    QCOMPARE(dupChildContent.value->plainText, QStringLiteral("UniqueKeyword"));

    // Image ref must be duplicated, not the BLOB itself.
    QCOMPARE(countRows(db.conn, "SELECT COUNT(*) FROM node_images;"), 1);
    QCOMPARE(countRows(db.conn, "SELECT COUNT(*) FROM node_image_refs;"), 2);

    // Deleting original must keep the image alive for the duplicated subtree.
    QVERIFY(db.repo.deletePermanently(*root.value).ok());
    QVERIFY(db.repo.loadImageBlob(*imgId.value).ok());

    // FTS must still match the duplicated child.
    const auto hits = db.repo.searchFts(QStringLiteral("UniqueKeyword"));
    QVERIFY2(hits.ok(), qPrintable(hits.error));
    QCOMPARE(hits.value->size(), std::size_t{1});
    QCOMPARE(hits.value->front().nodeId, dupChildIt->id);
}

void DatabaseRepositoryTest::ftsSearchHandlesDiacriticsCaseAndLifecycle() {
    TestDb db;
    QVERIFY(db.openAndInit());

    const auto nodeA = db.repo.createNode(std::nullopt, 0, QStringLiteral("Anotações"));
    const auto nodeB = db.repo.createNode(std::nullopt, 1, QStringLiteral("Recipes"));
    QVERIFY(nodeA.ok());
    QVERIFY(nodeB.ok());

    QVERIFY(db.repo
                .saveNodeContent(*nodeA.value, QStringLiteral("<p>Café com pão</p>"),
                                 QStringLiteral("Café com pão"))
                .ok());
    QVERIFY(db.repo
                .saveNodeContent(*nodeB.value, QStringLiteral("<p>Sourdough starter</p>"),
                                 QStringLiteral("Sourdough starter"))
                .ok());

    // Case- and accent-insensitive title match.
    const auto titleHits = db.repo.searchFts(QStringLiteral("anotacoes"));
    QVERIFY2(titleHits.ok(), qPrintable(titleHits.error));
    QVERIFY(containsHitId(*titleHits.value, *nodeA.value));
    QVERIFY(!containsHitId(*titleHits.value, *nodeB.value));

    // Case- and accent-insensitive body match.
    const auto bodyHits = db.repo.searchFts(QStringLiteral("CAFE PAO"));
    QVERIFY2(bodyHits.ok(), qPrintable(bodyHits.error));
    QCOMPARE(bodyHits.value->size(), std::size_t{1});
    QCOMPARE(bodyHits.value->front().nodeId, *nodeA.value);
    QVERIFY(!bodyHits.value->front().snippet.isEmpty());

    // Special FTS syntax characters must not crash or fail the query.
    const auto specialHits = db.repo.searchFts(QStringLiteral("\"unclosed - (test)"));
    QVERIFY2(specialHits.ok(), qPrintable(specialHits.error));
    QVERIFY(specialHits.value->empty());

    // Empty query returns empty results.
    const auto emptyHits = db.repo.searchFts(QStringLiteral("   "));
    QVERIFY(emptyHits.ok());
    QVERIFY(emptyHits.value->empty());

    // Updating content replaces old FTS terms.
    QVERIFY(db.repo
                .saveNodeContent(*nodeB.value, QStringLiteral("<p>Matcha latte</p>"),
                                 QStringLiteral("Matcha latte"))
                .ok());
    QVERIFY(db.repo.searchFts(QStringLiteral("sourdough")).value->empty());
    QVERIFY(containsHitId(*db.repo.searchFts(QStringLiteral("matcha")).value, *nodeB.value));

    // Renaming updates FTS title index.
    QVERIFY(db.repo.renameNode(*nodeB.value, QStringLiteral("Beverages")).ok());
    QVERIFY(db.repo.searchFts(QStringLiteral("recipes")).value->empty());
    QVERIFY(containsHitId(*db.repo.searchFts(QStringLiteral("beverages")).value, *nodeB.value));

    // Trashed nodes disappear from search and reappear on restore.
    QVERIFY(db.repo.moveToTrash(*nodeA.value, 1000).ok());
    QVERIFY(db.repo.searchFts(QStringLiteral("cafe")).value->empty());

    QVERIFY(db.repo.restoreFromTrash(*nodeA.value).ok());
    QVERIFY(containsHitId(*db.repo.searchFts(QStringLiteral("cafe")).value, *nodeA.value));
}

void DatabaseRepositoryTest::trashLifecycleRestorePromotionDeleteAndPurge() {
    TestDb db;
    QVERIFY(db.openAndInit());

    const auto parent = db.repo.createNode(std::nullopt, 0, QStringLiteral("Parent"));
    const auto child = db.repo.createNode(*parent.value, 0, QStringLiteral("Child"));
    const auto orphanCandidate = db.repo.createNode(*parent.value, 1, QStringLiteral("Child2"));
    QVERIFY(parent.ok());
    QVERIFY(child.ok());
    QVERIFY(orphanCandidate.ok());

    const auto imgChild = makeImage(QByteArray("child-img-bytes"), 16, 16);
    const auto childImgId = db.repo.storeImage(*child.value, imgChild, true);
    QVERIFY(childImgId.ok());

    // Soft-delete entire subtree at timestamp 1000.
    QVERIFY(db.repo.moveToTrash(*parent.value, 1000).ok());
    QVERIFY(db.repo.loadAllActiveNodes().value->empty());

    const auto trash = db.repo.loadTrashNodes();
    QVERIFY(trash.ok());
    QCOMPARE(trash.value->size(), std::size_t{3});
    for (const auto& node : *trash.value) {
        QVERIFY(node.isDeleted);
        QCOMPARE(node.deletedAt, std::int64_t{1000});
    }

    // Restoring child while its parent is still deleted promotes child to root.
    QVERIFY(db.repo.restoreFromTrash(*child.value).ok());
    const auto activeAfterRestore = db.repo.loadAllActiveNodes();
    QVERIFY(activeAfterRestore.ok());
    QCOMPARE(activeAfterRestore.value->size(), std::size_t{1});
    QCOMPARE(activeAfterRestore.value->front().id, *child.value);
    QVERIFY(!activeAfterRestore.value->front().parentId.has_value());

    // Permanent delete removes orphan BLOB.
    QVERIFY(db.repo.deletePermanently(*child.value).ok());
    QVERIFY(!db.repo.loadImageBlob(*childImgId.value).ok());
    QCOMPARE(countRows(db.conn, "SELECT COUNT(*) FROM node_images;"), 0);

    // Prepare expired and non-expired trash entries for retention purge.
    const auto expired = db.repo.createNode(std::nullopt, 0, QStringLiteral("Expired"));
    const auto recent = db.repo.createNode(std::nullopt, 1, QStringLiteral("Recent"));
    QVERIFY(expired.ok());
    QVERIFY(recent.ok());

    const auto expiredImg =
        db.repo.storeImage(*expired.value, makeImage("expired-blob", 8, 8), true);
    const auto recentImg = db.repo.storeImage(*recent.value, makeImage("recent-blob", 8, 8), true);
    QVERIFY(expiredImg.ok());
    QVERIFY(recentImg.ok());

    const std::int64_t now = 10'000'000;
    const std::int64_t thirtyDays = 30 * 86400;
    QVERIFY(db.repo.moveToTrash(*expired.value, now - thirtyDays).ok());
    QVERIFY(db.repo.moveToTrash(*recent.value, now - thirtyDays + 1).ok());

    // Purging with 30-day retention deletes parent + orphanCandidate (ts=1000) + expired.
    const auto purged = db.repo.purgeExpiredTrash(30, now);
    QVERIFY2(purged.ok(), qPrintable(purged.error));
    QCOMPARE(*purged.value, 3);

    const auto remainingTrash = db.repo.loadTrashNodes();
    QVERIFY(remainingTrash.ok());
    QCOMPARE(remainingTrash.value->size(), std::size_t{1});
    QVERIFY(containsNodeId(*remainingTrash.value, *recent.value));

    QVERIFY(!db.repo.loadImageBlob(*expiredImg.value).ok());
    QVERIFY(db.repo.loadImageBlob(*recentImg.value).ok());
}

void DatabaseRepositoryTest::imageStorageDeduplicationSyncAndOrphanCleanup() {
    TestDb db;
    QVERIFY(db.openAndInit());

    const auto node1 = db.repo.createNode(std::nullopt, 0, QStringLiteral("Node 1"));
    const auto node2 = db.repo.createNode(std::nullopt, 1, QStringLiteral("Node 2"));
    QVERIFY(node1.ok());
    QVERIFY(node2.ok());

    const auto imgA = makeImage(QByteArray("same-webp-payload"), 100, 50);
    const auto id1 = db.repo.storeImage(*node1.value, imgA, true);
    const auto id2 = db.repo.storeImage(*node2.value, imgA, true);
    QVERIFY2(id1.ok(), qPrintable(id1.error));
    QVERIFY2(id2.ok(), qPrintable(id2.error));
    QCOMPARE(*id1.value, *id2.value);
    QCOMPARE(countRows(db.conn, "SELECT COUNT(*) FROM node_images;"), 1);

    // Loaded BLOB matches byte-for-byte.
    const auto blob = db.repo.loadImageBlob(*id1.value);
    QVERIFY2(blob.ok(), qPrintable(blob.error));
    QCOMPARE(*blob.value, imgA.webpBlob);

    // Deduplication disabled creates a new row even with identical SHA-256.
    const auto id3 = db.repo.storeImage(*node1.value, imgA, false);
    QVERIFY2(id3.ok(), qPrintable(id3.error));
    QVERIFY(*id3.value != *id1.value);
    QCOMPARE(countRows(db.conn, "SELECT COUNT(*) FROM node_images;"), 2);

    // Removing id3 from node1 makes id3 orphaned and deletes its BLOB; id1 stays via node2.
    QVERIFY(db.repo.syncNodeImageRefs(*node1.value, {}).ok());
    QVERIFY(!db.repo.loadImageBlob(*id3.value).ok());
    QVERIFY(db.repo.loadImageBlob(*id1.value).ok());
    QCOMPARE(countRows(db.conn, "SELECT COUNT(*) FROM node_images;"), 1);

    // Removing id1 from node2 as well deletes the last BLOB.
    QVERIFY(db.repo.syncNodeImageRefs(*node2.value, {99999}).ok());
    QVERIFY(!db.repo.loadImageBlob(*id1.value).ok());
    QCOMPARE(countRows(db.conn, "SELECT COUNT(*) FROM node_images;"), 0);
}

void DatabaseRepositoryTest::failsCleanlyWhenConnectionClosed() {
    ste::SqliteConnection closedConn;
    ste::DatabaseRepository repo(closedConn);

    QVERIFY(!repo.initializeSchema().ok());
    QVERIFY(!repo.loadAllActiveNodes().ok());
    QVERIFY(!repo.loadTrashNodes().ok());
    QVERIFY(!repo.loadNodeContent(1).ok());
    QVERIFY(!repo.createNode(std::nullopt, 0, QStringLiteral("X")).ok());
    QVERIFY(!repo.searchFts(QStringLiteral("test")).ok());
}

QTEST_GUILESS_MAIN(DatabaseRepositoryTest)

#include "test_database_repository.moc"
