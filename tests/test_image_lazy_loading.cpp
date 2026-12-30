#include "app/SessionController.h"
#include "models/NodeTreeModel.h"
#include "persistence/DatabaseRepository.h"
#include "persistence/DatabaseWorker.h"
#include "persistence/SqliteConnection.h"
#include "services/ImagePipeline.h"
#include "ui/MainWindow.h"
#include "ui/NoteDocument.h"
#include "ui/NoteEditor.h"
#include "utils/SecureBuffer.h"

#include <QColor>
#include <QCoreApplication>
#include <QImage>
#include <QItemSelectionModel>
#include <QMetaObject>
#include <QScrollBar>
#include <QSignalSpy>
#include <QString>
#include <QTemporaryDir>
#include <QTextDocument>
#include <QThread>
#include <QTreeView>
#include <QUrl>
#include <QVariant>
#include <QtTest/QtTest>

#include <cstddef>
#include <memory>
#include <optional>
#include <vector>

namespace ste {

namespace {

class TestableNoteDocument : public NoteDocument {
public:
    using NoteDocument::loadResource;
    using NoteDocument::NoteDocument;
};

QImage makeSolidImage(int width, int height, const QColor& color) {
    QImage img(width, height, QImage::Format_ARGB32);
    img.fill(color);
    return img;
}

QString makeSpacerParagraphs(int count) {
    QString out;
    out.reserve(count * 24);
    for (int i = 0; i < count; ++i) {
        out += QStringLiteral("<p>Line %1 spacer text</p>").arg(i);
    }
    return out;
}

} // namespace

class TestImageLazyLoading : public QObject {
    Q_OBJECT

private slots:
    void placeholderExactDimensionsAndExternalSchemeBlocking() {
        TestableNoteDocument doc;
        doc.setHtml(QStringLiteral("<p>Before</p>"
                                   "<p><img src=\"db://img/101\" width=\"320\" height=\"180\"></p>"
                                   "<p>After</p>"));

        QSignalSpy reqSpy(&doc, &NoteDocument::imageRequested);

        // NFR-18: external and malformed schemes must be strictly blocked.
        QVERIFY(!doc.loadResource(QTextDocument::ImageResource,
                                  QUrl(QStringLiteral("http://example.com/101.png")))
                     .isValid());
        QVERIFY(!doc.loadResource(QTextDocument::ImageResource,
                                  QUrl(QStringLiteral("https://example.com/101.png")))
                     .isValid());
        QVERIFY(!doc.loadResource(QTextDocument::ImageResource,
                                  QUrl(QStringLiteral("file:///tmp/101.png")))
                     .isValid());
        QVERIFY(!doc.loadResource(QTextDocument::ImageResource,
                                  QUrl(QStringLiteral("db://img/101?cache=1")))
                     .isValid());
        QVERIFY(!doc.loadResource(QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/0")))
                     .isValid());
        QCOMPARE(reqSpy.count(), 0);

        // NFR-12: unloaded document image returns an exact-dimension lightweight placeholder.
        const QVariant placeholderVar =
            doc.loadResource(QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/101")));
        QVERIFY(placeholderVar.isValid());
        const QImage placeholder = qvariant_cast<QImage>(placeholderVar);
        QVERIFY(!placeholder.isNull());
        QCOMPARE(placeholder.size(), QSize(320, 180));
        QCOMPARE(placeholder.format(), QImage::Format_Mono);
        QCOMPARE(placeholder.pixelColor(0, 0), QColor(0x2A, 0x2A, 0x2A));
        QCOMPARE(placeholder.pixelColor(319, 179), QColor(0x2A, 0x2A, 0x2A));
        QCOMPARE(placeholder.pixelColor(0, 90), QColor(0x2A, 0x2A, 0x2A));
        QCOMPARE(placeholder.pixelColor(319, 90), QColor(0x2A, 0x2A, 0x2A));
        QCOMPARE(placeholder.pixelColor(1, 1), QColor(0x12, 0x12, 0x12));
        QCOMPARE(placeholder.pixelColor(160, 90), QColor(0x12, 0x12, 0x12));
        QCOMPARE(reqSpy.count(), 1);
        QCOMPARE(reqSpy.at(0).at(0).value<ImageId>(), ImageId{101});

        // Verify non-byte-aligned dimensions and 720p lightweight mono placeholder footprint.
        TestableNoteDocument docOdd;
        docOdd.setHtml(
            QStringLiteral("<p><img src=\"db://img/102\" width=\"13\" height=\"7\">"
                           "<img src=\"db://img/103\" width=\"1280\" height=\"720\"></p>"));
        const QImage oddPlaceholder = qvariant_cast<QImage>(docOdd.loadResource(
            QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/102"))));
        QCOMPARE(oddPlaceholder.size(), QSize(13, 7));
        QCOMPARE(oddPlaceholder.format(), QImage::Format_Mono);
        QCOMPARE(oddPlaceholder.pixelColor(0, 0), QColor(0x2A, 0x2A, 0x2A));
        QCOMPARE(oddPlaceholder.pixelColor(12, 0), QColor(0x2A, 0x2A, 0x2A));
        QCOMPARE(oddPlaceholder.pixelColor(12, 3), QColor(0x2A, 0x2A, 0x2A));
        QCOMPARE(oddPlaceholder.pixelColor(0, 6), QColor(0x2A, 0x2A, 0x2A));
        QCOMPARE(oddPlaceholder.pixelColor(12, 6), QColor(0x2A, 0x2A, 0x2A));
        QCOMPARE(oddPlaceholder.pixelColor(1, 1), QColor(0x12, 0x12, 0x12));
        QCOMPARE(oddPlaceholder.pixelColor(11, 5), QColor(0x12, 0x12, 0x12));

        const QImage hdPlaceholder = qvariant_cast<QImage>(docOdd.loadResource(
            QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/103"))));
        QCOMPARE(hdPlaceholder.size(), QSize(1280, 720));
        QCOMPARE(hdPlaceholder.format(), QImage::Format_Mono);
        QVERIFY(hdPlaceholder.sizeInBytes() <= 128 * 1024);

        // Once decoded and registered, loadResource() returns the decoded image.
        const QImage decoded = makeSolidImage(320, 180, QColor(0x22, 0x88, 0xCC));
        doc.registerDecodedImage(101, decoded);
        const QVariant decodedVar =
            doc.loadResource(QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/101")));
        QVERIFY(decodedVar.isValid());
        const QImage returned = qvariant_cast<QImage>(decodedVar);
        QCOMPARE(returned.size(), QSize(320, 180));
        QCOMPARE(returned.pixelColor(10, 10), QColor(0x22, 0x88, 0xCC));
    }

    void qcacheByteBudgetEvictionAndRetention() {
        NoteDocument doc;
        QVERIFY(doc.imageCacheLimitBytes() >= NoteDocument::kMinRecommendedImageCacheBytes);
        QVERIFY(doc.imageCacheLimitBytes() <= NoteDocument::kMaxRecommendedImageCacheBytes);

        // 100x100 ARGB32 = 40,000 bytes per image. Cap at 85,000 bytes -> holds at most 2 images.
        const QImage img1 = makeSolidImage(100, 100, Qt::red);
        const QImage img2 = makeSolidImage(100, 100, Qt::green);
        const QImage img3 = makeSolidImage(100, 100, Qt::blue);
        const std::size_t oneBytes = static_cast<std::size_t>(img1.sizeInBytes());
        doc.setImageCacheLimitBytes((oneBytes * 2) + 5000);

        doc.registerDecodedImage(1, img1);
        doc.registerDecodedImage(2, img2);
        QCOMPARE(doc.decodedImageCount(), 2);
        QVERIFY(doc.hasDecodedImage(1));
        QVERIFY(doc.hasDecodedImage(2));

        doc.registerDecodedImage(3, img3);
        QVERIFY(doc.imageCacheUsedBytes() <= doc.imageCacheLimitBytes());
        QCOMPARE(doc.decodedImageCount(), 2);
        QVERIFY(!doc.hasDecodedImage(1));
        QVERIFY(doc.hasDecodedImage(2));
        QVERIFY(doc.hasDecodedImage(3));

        QVERIFY(doc.retainOnlyDecodedImages(QSet<ImageId>{3}));
        QCOMPARE(doc.decodedImageCount(), 1);
        QVERIFY(!doc.hasDecodedImage(2));
        QVERIFY(doc.hasDecodedImage(3));
    }

    void viewportLazyLoadAndDistantUnloadOnScroll() {
        NoteEditor editor;
        editor.resize(480, 260);
        editor.show();
        QCoreApplication::processEvents();

        const QString html =
            QStringLiteral("<p><img src=\"db://img/1\" width=\"200\" height=\"100\"></p>") +
            makeSpacerParagraphs(60) +
            QStringLiteral("<p><img src=\"db://img/2\" width=\"200\" height=\"100\"></p>") +
            makeSpacerParagraphs(60) +
            QStringLiteral("<p><img src=\"db://img/3\" width=\"200\" height=\"100\"></p>");

        QSignalSpy loadSpy(&editor, &NoteEditor::imageLoadRequested);

        editor.loadLogicalHtml(html);
        editor.noteDocument()->setModified(false);
        editor.verticalScrollBar()->setValue(0);
        QCoreApplication::processEvents();

        editor.triggerVisibleImagesLoad();

        // At top of a long note: image 1 is visible, image 3 is far below viewport + 1 margin.
        const QSet<ImageId> topVisible = editor.visibleImageIds();
        QVERIFY(topVisible.contains(1));
        QVERIFY(!topVisible.contains(3));

        QSet<ImageId> requestedAtTop;
        for (int i = 0; i < loadSpy.count(); ++i) {
            requestedAtTop.insert(loadSpy.at(i).at(0).value<ImageId>());
        }
        QVERIFY(requestedAtTop.contains(1));
        QVERIFY(!requestedAtTop.contains(3));

        // Duplicate trigger while in-flight must not emit duplicate requests.
        const qsizetype countBeforeDuplicate = loadSpy.count();
        editor.triggerVisibleImagesLoad();
        QCOMPARE(loadSpy.count(), countBeforeDuplicate);

        // Delivering decoded image 1 must not mark document modified or jump scroll position.
        const int scrollBefore = editor.verticalScrollBar()->value();
        editor.applyDecodedImage(1, makeSolidImage(200, 100, QColor(0xAA, 0x44, 0x22)));
        QVERIFY(editor.noteDocument()->hasDecodedImage(1));
        QVERIFY(!editor.noteDocument()->isModified());
        QCOMPARE(editor.verticalScrollBar()->value(), scrollBefore);

        // Scroll to bottom: image 3 becomes visible and requested; distant image 1 is unloaded.
        loadSpy.clear();
        QVERIFY(editor.verticalScrollBar()->maximum() > 0);
        editor.verticalScrollBar()->setValue(editor.verticalScrollBar()->maximum());
        QCoreApplication::processEvents();

        const QSet<ImageId> bottomVisible = editor.visibleImageIds();
        QVERIFY(bottomVisible.contains(3));
        QVERIFY(!bottomVisible.contains(1));
        QVERIFY(!editor.noteDocument()->hasDecodedImage(1));

        QSet<ImageId> requestedAtBottom;
        for (int i = 0; i < loadSpy.count(); ++i) {
            requestedAtBottom.insert(loadSpy.at(i).at(0).value<ImageId>());
        }
        QVERIFY(requestedAtBottom.contains(3));
    }

    void switchingNodesClearsPreviousImageCache() {
        NoteEditor editor;
        NoteDocument docA;
        NoteDocument docB;

        editor.setActiveNoteDocument(&docA);
        docA.registerDecodedImage(10, makeSolidImage(64, 64, Qt::yellow));
        docA.registerDecodedImage(11, makeSolidImage(64, 64, Qt::cyan));
        QCOMPARE(docA.decodedImageCount(), 2);
        QVERIFY(docA.imageCacheUsedBytes() > 0);

        editor.setActiveNoteDocument(&docB);
        QCOMPARE(docA.decodedImageCount(), 0);
        QCOMPARE(docA.imageCacheUsedBytes(), std::size_t{0});
    }

    void asyncWebpFetchAndDecodeWithoutMarkingDirty() {
        const QImage source = makeSolidImage(160, 120, QColor(0x33, 0xCC, 0x66));
        const Result<EncodedImage> encoded = ImagePipeline::processAndEncode(source);
        QVERIFY(encoded.ok());
        QVERIFY(!encoded.value->webpBlob.isEmpty());

        SessionController session;
        NoteEditor editor;
        editor.resize(480, 320);

        int fetchRequests = 0;
        connect(&editor, &NoteEditor::imageLoadRequested, &session,
                &SessionController::requestImageLoad);
        connect(&session, &SessionController::imageDecoded, &editor,
                &NoteEditor::applyDecodedImage);
        connect(&session, &SessionController::requestFetchImageBlob, this,
                [&session, &fetchRequests, blob = encoded.value->webpBlob](ImageId id) {
                    ++fetchRequests;
                    QMetaObject::invokeMethod(
                        &session, [&session, id, blob]() { session.onImageBlobLoaded(id, blob); },
                        Qt::QueuedConnection);
                });

        editor.loadLogicalHtml(
            QStringLiteral("<p><img src=\"db://img/77\" width=\"160\" height=\"120\"></p>"));
        editor.noteDocument()->setModified(false);

        // Request twice before event loop runs to verify in-flight deduplication.
        editor.triggerVisibleImagesLoad();
        session.requestImageLoad(77);
        QCOMPARE(fetchRequests, 1);

        QTRY_VERIFY_WITH_TIMEOUT(editor.noteDocument()->hasDecodedImage(77), 5000);
        QVERIFY(!editor.noteDocument()->isModified());
        QVERIFY(!session.isDirty());
    }

    void resourceCacheOverridesPlaceholderAndReleasesMemoryOnUnload() {
        NoteDocument doc;
        doc.setHtml(
            QStringLiteral("<p><img src=\"db://img/202\" width=\"240\" height=\"160\"></p>"));
        doc.setModified(false);

        const QUrl url(QStringLiteral("db://img/202"));

        // 1. First resource() call populates QTextDocument's internal cachedResources with
        //    the lightweight monochrome placeholder.
        const QImage initialImg =
            qvariant_cast<QImage>(doc.resource(QTextDocument::ImageResource, url));
        QCOMPARE(initialImg.size(), QSize(240, 160));
        QCOMPARE(initialImg.format(), QImage::Format_Mono);

        // 2. Registering the decoded image must override the cached placeholder via resource().
        QImage decoded = makeSolidImage(240, 160, QColor(0xEE, 0x55, 0x11));
        QVERIFY(decoded.isDetached());
        doc.registerDecodedImage(202, decoded);
        QVERIFY(!decoded.isDetached()); // Document cache now shares the pixel buffer.
        QVERIFY(!doc.isModified());

        {
            const QImage rendered =
                qvariant_cast<QImage>(doc.resource(QTextDocument::ImageResource, url));
            QCOMPARE(rendered.size(), QSize(240, 160));
            QCOMPARE(rendered.pixelColor(10, 10), QColor(0xEE, 0x55, 0x11));
        }

        // 3. Unloading must release every COW reference held by NoteDocument and QTextDocument.
        QVERIFY(doc.retainOnlyDecodedImages(QSet<ImageId>{}));
        QVERIFY(!doc.isModified());
        QVERIFY(decoded.isDetached());

        // 4. After unloading, resource() falls back to the lightweight placeholder again.
        const QImage afterUnload =
            qvariant_cast<QImage>(doc.resource(QTextDocument::ImageResource, url));
        QCOMPARE(afterUnload.size(), QSize(240, 160));
        QCOMPARE(afterUnload.format(), QImage::Format_Mono);
    }

    void multiNodeSwitchWhileEncodingAndCacheMissBounceNeverLeaveGrayImages() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString dbPath = tempDir.filePath(QStringLiteral("lazy-race.db"));

        auto makePass = []() {
            auto buf = std::make_shared<SecureBuffer>(16);
            buf->assign("race-test-pass");
            return buf;
        };

        // Seed 12 nodes (> kMaxCachedDocuments = 10) across hierarchies.
        {
            SqliteConnection conn;
            QVERIFY(conn.open(dbPath, *makePass()).ok());
            DatabaseRepository repo(conn);
            QVERIFY(repo.initializeSchema().ok());
            const auto rootA = repo.createNode(std::nullopt, 0, QStringLiteral("Work"));
            QVERIFY(rootA.ok());
            for (int i = 0; i < 6; ++i) {
                QVERIFY(
                    repo.createNode(*rootA.value, i, QStringLiteral("WorkChild %1").arg(i)).ok());
            }
            const auto rootB = repo.createNode(std::nullopt, 1, QStringLiteral("Personal"));
            QVERIFY(rootB.ok());
            for (int i = 0; i < 4; ++i) {
                QVERIFY(repo.createNode(*rootB.value, i, QStringLiteral("PersonalChild %1").arg(i))
                            .ok());
            }
            conn.close();
        }

        QThread workerThread;
        DatabaseWorker worker;
        worker.moveToThread(&workerThread);
        workerThread.start();

        MainWindow window;
        window.resize(900, 620);
        window.bindDatabaseWorker(&worker);

        bool opened = false;
        std::vector<NodeMeta> nodes;
        connect(
            &worker, &DatabaseWorker::databaseOpened, &window,
            [&](bool ok, const QString&, std::vector<NodeMeta> activeNodes) {
                nodes = activeNodes;
                window.nodeTreeModel()->resetFromMetadata(std::move(activeNodes));
                window.expandAllNodes();
                opened = ok;
            },
            Qt::QueuedConnection);

        QSignalSpy loadFailSpy(window.sessionController(), &SessionController::imageLoadFailed);
        QSignalSpy readySpy(window.sessionController(), &SessionController::imageReady);

        const auto openPass = makePass();
        QMetaObject::invokeMethod(
            &worker, [&worker, dbPath, openPass]() { worker.openDatabase(dbPath, openPass, 30); },
            Qt::QueuedConnection);

        window.show();
        QTRY_VERIFY_WITH_TIMEOUT(opened, 5000);
        QVERIFY(nodes.size() >= 12);

        auto selectNodeInTree = [&](NodeId id) {
            const QModelIndex idx = window.nodeTreeModel()->indexForNodeId(id);
            QVERIFY(idx.isValid());
            window.sidebarTreeView()->selectionModel()->setCurrentIndex(
                idx, QItemSelectionModel::ClearAndSelect);
        };

        const NodeId nodeA = nodes[2].id;
        const NodeId nodeB = nodes[9].id;
        const NodeId nodeEmpty = nodes[0].id;

        // 1. Insert 6 images in nodeA and immediately switch across all 12 nodes (>10 LRU eviction)
        //    before background WebP encodes finish.
        selectNodeInTree(nodeA);
        QTRY_COMPARE(window.sessionController()->activeNodeId(), std::optional<NodeId>(nodeA));
        QTest::qWait(30);

        for (int i = 0; i < 6; ++i) {
            const QImage img = makeSolidImage(320, 200, QColor(40 + i * 30, 120, 200 - i * 20));
            QVERIFY(window.noteEditor()->insertInlineImage(img) > 0);
            window.noteEditor()->insertPlainText(QStringLiteral("\n"));
        }

        for (const NodeMeta& meta : nodes) {
            selectNodeInTree(meta.id);
            QCoreApplication::processEvents();
        }

        QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 6, 5000);
        // Let the final background resolved-HTML save settle on DatabaseWorker.
        QTest::qWait(150);

        // 2. Return to nodeA after >10-node eviction: HTML must have 0 pending_ tags and all
        //    visible images must decode to real pixels (not gray Format_Mono placeholders).
        selectNodeInTree(nodeA);
        QTest::qWait(150);
        const QString resolvedHtml = window.noteEditor()->toLogicalHtml();
        QCOMPARE(resolvedHtml.count(QStringLiteral("db://img/pending_")), qsizetype{0});
        QCOMPARE(NoteDocument::extractImageIds(resolvedHtml).size(), std::size_t{6});

        QTRY_VERIFY_WITH_TIMEOUT(!window.noteEditor()->visibleImageIds().isEmpty(), 3000);
        for (const ImageId id : window.noteEditor()->visibleImageIds()) {
            QTRY_VERIFY_WITH_TIMEOUT(window.noteEditor()->noteDocument()->hasDecodedImage(id),
                                     3000);
            const QImage rendered =
                qvariant_cast<QImage>(window.noteEditor()->noteDocument()->resource(
                    QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/%1").arg(id))));
            QVERIFY(!rendered.isNull());
            QVERIFY(rendered.format() != QImage::Format_Mono);
        }

        // 3. Cache-miss node bounce: switch away to clear nodeA's QCache, invalidate nodeEmpty so
        //    selecting it misses NoteCache, then bounce nodeA -> nodeEmpty -> nodeA in the same
        //    tick and verify visible images still reload instead of sticking on gray placeholders.
        selectNodeInTree(nodeB);
        QTest::qWait(80);
        window.sessionController()->invalidateNode(nodeEmpty);

        selectNodeInTree(nodeA);
        selectNodeInTree(nodeEmpty);
        selectNodeInTree(nodeA);

        for (const ImageId id : window.noteEditor()->visibleImageIds()) {
            QTRY_VERIFY_WITH_TIMEOUT(window.noteEditor()->noteDocument()->hasDecodedImage(id),
                                     3000);
            const QImage rendered =
                qvariant_cast<QImage>(window.noteEditor()->noteDocument()->resource(
                    QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/%1").arg(id))));
            QVERIFY(!rendered.isNull());
            QVERIFY(rendered.format() != QImage::Format_Mono);
        }
        QCOMPARE(loadFailSpy.count(), qsizetype{0});

        window.bindDatabaseWorker(nullptr);
        QMetaObject::invokeMethod(
            &worker, [&worker]() { worker.closeDatabase(false, 0, QString{}); },
            Qt::BlockingQueuedConnection);
        workerThread.quit();
        workerThread.wait();
    }

    void mergedConsecutiveIdenticalImageFragmentStaysVisibleWhenScrolled() {
        NoteEditor editor;
        editor.resize(480, 260);
        editor.show();
        QCoreApplication::processEvents();

        // 12 consecutive identical <img> tags inside ONE paragraph without newlines:
        // Qt merges all 12 U+FFFC characters into a single QTextFragment of length 12.
        QString imgs;
        for (int i = 0; i < 12; ++i) {
            imgs += QStringLiteral("<img src=\"db://img/1\" width=\"300\" height=\"400\">");
        }
        editor.loadLogicalHtml(QStringLiteral("<p>%1</p>").arg(imgs));
        editor.applyDecodedImage(1, makeSolidImage(300, 400, QColor(0x44, 0xAA, 0xFF)));
        QCoreApplication::processEvents();

        QScrollBar* vbar = editor.verticalScrollBar();
        QVERIFY(vbar->maximum() > 1500);

        // Scroll to the middle and bottom of the single merged fragment: ImageId 1 must remain
        // detected as visible and must NOT be unloaded into a gray placeholder.
        vbar->setValue(vbar->maximum() / 2);
        QCoreApplication::processEvents();
        QVERIFY(editor.visibleImageIds().contains(1));
        QVERIFY(editor.noteDocument()->hasDecodedImage(1));

        vbar->setValue(vbar->maximum());
        QCoreApplication::processEvents();
        QVERIFY(editor.visibleImageIds().contains(1));
        QVERIFY(editor.noteDocument()->hasDecodedImage(1));
    }
};

} // namespace ste

QTEST_MAIN(ste::TestImageLazyLoading)
#include "test_image_lazy_loading.moc"
