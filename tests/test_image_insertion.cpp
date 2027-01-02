#include "app/SessionController.h"
#include "persistence/DatabaseWorker.h"
#include "ui/MainWindow.h"
#include "ui/NoteDocument.h"
#include "ui/NoteEditor.h"
#include "utils/SecureBuffer.h"

#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QColor>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QImage>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>
#include <QtTest/QtTest>

#include <memory>
#include <string_view>
#include <vector>

namespace {

QImage makeTestImage(int width, int height, const QColor& baseColor, const QColor& accentColor) {
    QImage img(width, height, QImage::Format_RGBA8888);
    img.fill(baseColor);
    QPainter painter(&img);
    painter.fillRect(width / 4, height / 4, width / 2, height / 2, accentColor);
    return img;
}

std::shared_ptr<ste::SecureBuffer> makePassphrase(std::string_view text) {
    auto buf = std::make_shared<ste::SecureBuffer>(text.size());
    buf->assign(text);
    return buf;
}

} // namespace

class TestImageInsertion : public QObject {
    Q_OBJECT

private slots:
    void testExtractImageIds();
    void testPendingResourceAndPromotion();
    void testPasteImageAndSilentResolution();
    void testDragAndDropImageAndFileUrl();
    void testContextMenuInsertImage();
    void testAsyncPipelineAndDeduplicationEndToEnd();
    void testRapidBurstCoalescing();
    void testTransientImageCacheBoundedAndReleased();
    void testRichPasteWithEmbeddedImagesUsesWebPPipeline();
};

void TestImageInsertion::testExtractImageIds() {
    QVERIFY(ste::NoteDocument::extractImageIds(QString{}).empty());

    const QString html = QStringLiteral("<p><img src=\"db://img/42\" width=\"100\" height=\"80\" />"
                                        "<IMG SRC='db://img/7' width='50' height='50'>"
                                        "<img src=\"db://img/42\">"
                                        "<img src=\"db://img/pending_1\">"
                                        "<img src=\"db://img/pending/2\">"
                                        "<img src=\"https://example.com/blocked.png\">"
                                        "<img src=\"file:///tmp/local.png\">"
                                        "<img src=\"db://img/0\">"
                                        "<img src=\"db://img/99?query=1\">"
                                        "<img src=\"db://img/15\"></p>");

    const std::vector<ste::ImageId> ids = ste::NoteDocument::extractImageIds(html);
    const std::vector<ste::ImageId> expected = {42, 7, 15};
    QCOMPARE(ids, expected);
}

void TestImageInsertion::testPendingResourceAndPromotion() {
    ste::NoteDocument doc;
    QSignalSpy requestedSpy(&doc, &ste::NoteDocument::imageRequested);

    const QImage img = makeTestImage(120, 80, QColor(Qt::white), QColor(Qt::blue));
    doc.registerPendingImage(3, img);

    const QVariant pendingVar =
        doc.resource(QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/pending_3")));
    QVERIFY(pendingVar.isValid());
    const QImage loadedPending = qvariant_cast<QImage>(pendingVar);
    QCOMPARE(loadedPending.size(), QSize(120, 80));
    QCOMPARE(requestedSpy.count(), 0);

    // Non-internal schemes remain strictly blocked (NFR-18).
    QVERIFY(!doc.resource(QTextDocument::ImageResource,
                          QUrl(QStringLiteral("https://example.com/a.png")))
                 .isValid());
    QVERIFY(!doc.resource(QTextDocument::ImageResource, QUrl(QStringLiteral("file:///tmp/a.png")))
                 .isValid());

    // Promote pending image to final ImageId without re-decoding.
    QVERIFY(doc.resolvePendingImage(3, 55));
    QVERIFY(doc.takePendingImage(3).isNull());

    const QVariant promotedVar =
        doc.resource(QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/55")));
    QVERIFY(promotedVar.isValid());
    QCOMPARE(qvariant_cast<QImage>(promotedVar).size(), QSize(120, 80));
    QCOMPARE(requestedSpy.count(), 0);
}

void TestImageInsertion::testPasteImageAndSilentResolution() {
    ste::NoteEditor editor;
    editor.setPlainText(QStringLiteral("Hello "));
    editor.moveCursor(QTextCursor::End);

    QSignalSpy insertSpy(&editor, &ste::NoteEditor::imageInsertRequested);

    // Large image (> 960x540) must be capped within 960x540 in HTML without upscaling.
    const QImage largeImage = makeTestImage(2000, 1000, QColor(Qt::white), QColor(Qt::red));
    QApplication::clipboard()->setImage(largeImage);
    editor.paste();

    QCOMPARE(insertSpy.count(), 1);
    const int token = insertSpy.at(0).at(0).toInt();
    QVERIFY(token > 0);

    const QString pendingHtml = editor.toLogicalHtml();
    QVERIFY(pendingHtml.contains(QStringLiteral("db://img/pending_%1").arg(token)));
    QVERIFY(pendingHtml.contains(QStringLiteral("width=\"960\"")));
    QVERIFY(pendingHtml.contains(QStringLiteral("height=\"480\"")));

    const int cursorPosBefore = editor.textCursor().position();
    QVERIFY(editor.noteDocument()->isUndoAvailable());

    QVERIFY(editor.resolvePendingImage(token, 101, 960, 480));

    // Silent replacement preserves cursor position and joins the image's undo block
    // without clearing history or adding an extra user-visible undo step.
    QCOMPARE(editor.textCursor().position(), cursorPosBefore);
    QVERIFY(editor.noteDocument()->isUndoAvailable());

    const QString resolvedHtml = editor.toLogicalHtml();
    QVERIFY(!resolvedHtml.contains(QStringLiteral("db://img/pending_")));
    QVERIFY(resolvedHtml.contains(QStringLiteral("db://img/101")));
    QCOMPARE(ste::NoteDocument::extractImageIds(resolvedHtml), std::vector<ste::ImageId>{101});

    editor.undo();
    QVERIFY(!editor.toLogicalHtml().contains(QStringLiteral("<img")));
    QVERIFY(!editor.noteDocument()->isUndoAvailable());
    editor.redo();
    QVERIFY(editor.toLogicalHtml().contains(QStringLiteral("db://img/101")));
}

void TestImageInsertion::testDragAndDropImageAndFileUrl() {
    ste::NoteEditor editor;
    editor.resize(400, 300);
    QSignalSpy insertSpy(&editor, &ste::NoteEditor::imageInsertRequested);

    // 1. Drop QImage directly.
    {
        QMimeData mimeData;
        const QImage droppedImg = makeTestImage(200, 150, QColor(Qt::white), QColor(Qt::green));
        mimeData.setImageData(droppedImg);

        QDragEnterEvent enterEvent(QPointF(20.0, 20.0), Qt::CopyAction, &mimeData, Qt::LeftButton,
                                   Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(), &enterEvent);
        QVERIFY(enterEvent.isAccepted());

        QDropEvent dropEvent(QPointF(20.0, 20.0), Qt::CopyAction, &mimeData, Qt::LeftButton,
                             Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(), &dropEvent);
    }

    QCOMPARE(insertSpy.count(), 1);
    const int token1 = insertSpy.at(0).at(0).toInt();
    QVERIFY(editor.toLogicalHtml().contains(QStringLiteral("db://img/pending_%1").arg(token1)));

    // 2. Drop local image file URL.
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString filePath = tempDir.filePath(QStringLiteral("dropped.png"));
    const QImage fileImg = makeTestImage(320, 240, QColor(Qt::white), QColor(Qt::darkMagenta));
    QVERIFY(fileImg.save(filePath, "PNG"));

    {
        QMimeData mimeData;
        mimeData.setUrls({QUrl::fromLocalFile(filePath)});

        QDragEnterEvent enterEvent(QPointF(20.0, 20.0), Qt::CopyAction, &mimeData, Qt::LeftButton,
                                   Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(), &enterEvent);
        QVERIFY(enterEvent.isAccepted());

        QDropEvent dropEvent(QPointF(20.0, 20.0), Qt::CopyAction, &mimeData, Qt::LeftButton,
                             Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(), &dropEvent);
    }

    QCOMPARE(insertSpy.count(), 2);
    const int token2 = insertSpy.at(1).at(0).toInt();
    QVERIFY(token2 > token1);
    QVERIFY(editor.toLogicalHtml().contains(QStringLiteral("db://img/pending_%1").arg(token2)));
}

void TestImageInsertion::testContextMenuInsertImage() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString filePath = tempDir.filePath(QStringLiteral("picked.png"));
    const QImage pickedImg = makeTestImage(160, 90, QColor(Qt::white), QColor(Qt::darkCyan));
    QVERIFY(pickedImg.save(filePath, "PNG"));

    ste::NoteEditor editor;
    editor.setImageFilePickerCallback([filePath]() { return filePath; });
    QSignalSpy insertSpy(&editor, &ste::NoteEditor::imageInsertRequested);

    std::unique_ptr<QMenu> menu = editor.createEditorContextMenu();
    QVERIFY(menu != nullptr);

    QAction* insertAction = nullptr;
    for (QAction* action : menu->actions()) {
        if (action->text() == QStringLiteral("Insert Image...")) {
            insertAction = action;
            break;
        }
    }
    QVERIFY(insertAction != nullptr);

    insertAction->trigger();
    QCOMPARE(insertSpy.count(), 1);
    const int token = insertSpy.at(0).at(0).toInt();
    QVERIFY(editor.toLogicalHtml().contains(QStringLiteral("db://img/pending_%1").arg(token)));
}

void TestImageInsertion::testAsyncPipelineAndDeduplicationEndToEnd() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString dbPath = tempDir.filePath(QStringLiteral("images.db"));

    QThread workerThread;
    auto* worker = new ste::DatabaseWorker();
    worker->moveToThread(&workerThread);
    QObject::connect(&workerThread, &QThread::finished, worker, &QObject::deleteLater);
    workerThread.start();

    QSignalSpy openedSpy(worker, &ste::DatabaseWorker::databaseOpened);
    QSignalSpy treeSpy(worker, &ste::DatabaseWorker::treeNodesUpdated);

    QMetaObject::invokeMethod(
        worker,
        [worker, dbPath]() { worker->openDatabase(dbPath, makePassphrase("test-pass-123"), 30); },
        Qt::QueuedConnection);
    QVERIFY(openedSpy.wait(5000));
    QVERIFY(openedSpy.at(0).at(0).toBool());

    QMetaObject::invokeMethod(
        worker, [worker]() { worker->createNode(std::nullopt, 0, QStringLiteral("Image Note")); },
        Qt::QueuedConnection);
    QVERIFY(treeSpy.wait(5000));
    const auto activeNodes = treeSpy.at(0).at(0).value<std::vector<ste::NodeMeta>>();
    QVERIFY(!activeNodes.empty());
    const ste::NodeId nodeId = activeNodes.front().id;

    ste::MainWindow window;
    window.bindDatabaseWorker(worker);
    QVERIFY(window.sessionController()->imageDeduplicationEnabled());

    QSignalSpy contentReadySpy(window.sessionController(),
                               &ste::SessionController::noteContentReady);
    QSignalSpy imageReadySpy(window.sessionController(), &ste::SessionController::imageReady);
    QSignalSpy saveCompletedSpy(window.sessionController(),
                                &ste::SessionController::nodeSaveCompleted);

    window.sessionController()->selectNode(nodeId);
    QVERIFY(contentReadySpy.wait(5000));

    // 1. Insert first image asynchronously (QtConcurrent::run -> DatabaseWorker::storeImageAsync).
    const QImage imgA = makeTestImage(300, 200, QColor(Qt::white), QColor(Qt::blue));
    const int token1 = window.noteEditor()->insertInlineImage(imgA);
    QVERIFY(token1 > 0);
    QVERIFY(window.noteEditor()->toLogicalHtml().contains(
        QStringLiteral("db://img/pending_%1").arg(token1)));

    QVERIFY(imageReadySpy.wait(5000));
    QCOMPARE(imageReadySpy.count(), 1);
    const ste::NodeId readyNode1 = imageReadySpy.at(0).at(0).value<ste::NodeId>();
    const int readyToken1 = imageReadySpy.at(0).at(1).toInt();
    const ste::ImageId finalId1 = imageReadySpy.at(0).at(2).value<ste::ImageId>();
    const int readyW1 = imageReadySpy.at(0).at(3).toInt();
    const int readyH1 = imageReadySpy.at(0).at(4).toInt();
    QCOMPARE(readyNode1, nodeId);
    QCOMPARE(readyToken1, token1);
    QVERIFY(finalId1 > 0);
    QCOMPARE(readyW1, 300);
    QCOMPARE(readyH1, 200);

    const QString htmlAfter1 = window.noteEditor()->toLogicalHtml();
    QVERIFY(!htmlAfter1.contains(QStringLiteral("db://img/pending_")));
    QVERIFY(htmlAfter1.contains(QStringLiteral("db://img/%1").arg(finalId1)));

    // 2. Insert identical image again: SHA-256 deduplication (NFR-13) must reuse finalId1.
    const int token2 = window.noteEditor()->insertInlineImage(imgA);
    QVERIFY(token2 > token1);
    QVERIFY(imageReadySpy.wait(5000));
    QCOMPARE(imageReadySpy.count(), 2);
    const ste::ImageId finalId2 = imageReadySpy.at(1).at(2).value<ste::ImageId>();
    QCOMPARE(finalId2, finalId1);

    // 3. Insert a distinct image: must allocate a new ImageId.
    const QImage imgB = makeTestImage(240, 180, QColor(Qt::yellow), QColor(Qt::darkRed));
    const int token3 = window.noteEditor()->insertInlineImage(imgB);
    QVERIFY(token3 > token2);
    QVERIFY(imageReadySpy.wait(5000));
    QCOMPARE(imageReadySpy.count(), 3);
    const ste::ImageId finalId3 = imageReadySpy.at(2).at(2).value<ste::ImageId>();
    QVERIFY(finalId3 > 0);
    QVERIFY(finalId3 != finalId1);

    const std::vector<ste::ImageId> extracted =
        ste::NoteDocument::extractImageIds(window.noteEditor()->toLogicalHtml());
    const std::vector<ste::ImageId> expectedIds = {finalId1, finalId3};
    QCOMPARE(extracted, expectedIds);

    // 4. Flush node content and verify save succeeds with synchronized imageIds.
    window.sessionController()->markDirty();
    QVERIFY(window.sessionController()->flushNow());
    QVERIFY(saveCompletedSpy.wait(5000));
    QVERIFY(saveCompletedSpy.at(0).at(1).toBool());

    window.bindDatabaseWorker(nullptr);
    QMetaObject::invokeMethod(
        worker, [worker]() { worker->closeDatabase(false, 0, QString{}); },
        Qt::BlockingQueuedConnection);
    workerThread.quit();
    workerThread.wait();
}

void TestImageInsertion::testRapidBurstCoalescing() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString dbPath = tempDir.filePath(QStringLiteral("burst.db"));

    QThread workerThread;
    auto* worker = new ste::DatabaseWorker();
    worker->moveToThread(&workerThread);
    QObject::connect(&workerThread, &QThread::finished, worker, &QObject::deleteLater);
    workerThread.start();

    QSignalSpy openedSpy(worker, &ste::DatabaseWorker::databaseOpened);
    QSignalSpy treeSpy(worker, &ste::DatabaseWorker::treeNodesUpdated);

    QMetaObject::invokeMethod(
        worker,
        [worker, dbPath]() { worker->openDatabase(dbPath, makePassphrase("burst-pass-123"), 30); },
        Qt::QueuedConnection);
    QVERIFY(openedSpy.wait(5000));
    QVERIFY(openedSpy.at(0).at(0).toBool());

    QMetaObject::invokeMethod(
        worker, [worker]() { worker->createNode(std::nullopt, 0, QStringLiteral("Burst Note")); },
        Qt::QueuedConnection);
    QVERIFY(treeSpy.wait(5000));
    const auto activeNodes = treeSpy.at(0).at(0).value<std::vector<ste::NodeMeta>>();
    QVERIFY(!activeNodes.empty());
    const ste::NodeId nodeId = activeNodes.front().id;

    ste::MainWindow window;
    window.bindDatabaseWorker(worker);

    QSignalSpy contentReadySpy(window.sessionController(),
                               &ste::SessionController::noteContentReady);
    QSignalSpy storeRequestSpy(window.sessionController(),
                               &ste::SessionController::requestStoreImage);
    QSignalSpy imageReadySpy(window.sessionController(), &ste::SessionController::imageReady);

    window.sessionController()->selectNode(nodeId);
    QVERIFY(contentReadySpy.wait(5000));

    const QImage largeImg = makeTestImage(1920, 1080, QColor(Qt::white), QColor(Qt::darkBlue));
    QApplication::clipboard()->setImage(largeImg);

    constexpr int kBurstCount = 20;
    for (int i = 0; i < kBurstCount; ++i) {
        window.noteEditor()->paste();
    }

    QTRY_COMPARE_WITH_TIMEOUT(imageReadySpy.count(), kBurstCount, 5000);
    // All 20 identical in-flight pastes must coalesce into a single encode + store request.
    QCOMPARE(storeRequestSpy.count(), 1);
    // Once the burst resolves, NoteEditor must release transient clipboard/normalized bitmaps.
    QCOMPARE(window.noteEditor()->transientImageCacheBytes(), std::size_t{0});

    const QString finalHtml = window.noteEditor()->toLogicalHtml();
    QVERIFY(!finalHtml.contains(QStringLiteral("db://img/pending_")));
    const auto ids = ste::NoteDocument::extractImageIds(finalHtml);
    QCOMPARE(ids.size(), std::size_t{1});

    // Cached/displayed image in NoteDocument is normalized to <= 960x540,
    // while the OS clipboard retains the untouched original 1920x1080 image.
    const QImage displayed = qvariant_cast<QImage>(window.noteEditor()->noteDocument()->resource(
        QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/%1").arg(ids.front()))));
    QCOMPARE(displayed.size(), QSize(960, 540));
    QCOMPARE(QApplication::clipboard()->image().size(), QSize(1920, 1080));

    // Dark transparent PNG receives a white background immediately in the editor preview.
    QImage darkTransparent(200, 120, QImage::Format_RGBA8888);
    darkTransparent.fill(Qt::transparent);
    {
        QPainter p(&darkTransparent);
        p.fillRect(40, 20, 120, 80, QColor(15, 15, 15, 255));
    }
    const int darkToken = window.noteEditor()->insertInlineImage(darkTransparent);
    QVERIFY(darkToken > 0);
    const QImage darkPreview = qvariant_cast<QImage>(window.noteEditor()->noteDocument()->resource(
        QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/pending_%1").arg(darkToken))));
    QCOMPARE(darkPreview.pixelColor(0, 0), QColor(255, 255, 255, 255));

    window.bindDatabaseWorker(nullptr);
    QMetaObject::invokeMethod(
        worker, [worker]() { worker->closeDatabase(false, 0, QString{}); },
        Qt::BlockingQueuedConnection);
    workerThread.quit();
    workerThread.wait();
}

void TestImageInsertion::testTransientImageCacheBoundedAndReleased() {
    ste::NoteEditor editor;

    // 1. Inserting a 1920x1080 image downscales to 960x540 (~2.07 MB) for synchronous burst
    //    reuse, and releases m_lastNormalizedImage on the next event-loop tick once settled.
    const QImage fullHd = makeTestImage(1920, 1080, QColor(Qt::white), QColor(Qt::darkGreen));
    const int token1 = editor.insertInlineImage(fullHd);
    QVERIFY(token1 > 0);
    QVERIFY(editor.transientImageCacheBytes() > 0);
    QVERIFY(editor.transientImageCacheBytes() <= 2560ULL * 1024ULL);

    QCoreApplication::processEvents();
    QCOMPARE(editor.transientImageCacheBytes(), std::size_t{0});

    // 2. Switching active NoteDocument clears any transient cached bitmap immediately.
    const int token2 = editor.insertInlineImage(fullHd);
    QVERIFY(token2 > token1);
    QVERIFY(editor.transientImageCacheBytes() > 0);
    ste::NoteDocument otherDoc;
    editor.setActiveNoteDocument(&otherDoc);
    QCOMPARE(editor.transientImageCacheBytes(), std::size_t{0});

    // 3. Tall 1280x1600 bitmap is bounded to 432x540 (<= 960x540) and releases on next tick.
    const QImage tallImage = makeTestImage(1280, 1600, QColor(Qt::white), QColor(Qt::blue));
    const int token3 = editor.insertInlineImage(tallImage);
    QVERIFY(token3 > token2);
    QVERIFY(editor.transientImageCacheBytes() <= 1024ULL * 1024ULL);
    QCoreApplication::processEvents();
    QCOMPARE(editor.transientImageCacheBytes(), std::size_t{0});
}

void TestImageInsertion::testRichPasteWithEmbeddedImagesUsesWebPPipeline() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString dbPath = tempDir.filePath(QStringLiteral("rich_images.db"));

    // Create a local PNG file for <img src="file:///..."> ingestion.
    const QString localFilePath = tempDir.filePath(QStringLiteral("local_embed.png"));
    const QImage localImg = makeTestImage(220, 140, QColor(Qt::white), QColor(Qt::darkYellow));
    QVERIFY(localImg.save(localFilePath, "PNG"));

    // Create an oversized dark transparent PNG encoded as data:image/png;base64,...
    QImage darkTransparent(1600, 900, QImage::Format_RGBA8888);
    darkTransparent.fill(Qt::transparent);
    {
        QPainter p(&darkTransparent);
        p.fillRect(200, 150, 1200, 600, QColor(12, 12, 12, 255));
    }
    QByteArray pngBytes;
    {
        QBuffer buf(&pngBytes);
        QVERIFY(buf.open(QIODevice::WriteOnly));
        QVERIFY(darkTransparent.save(&buf, "PNG"));
    }
    const QString dataUri =
        QStringLiteral("data:image/png;base64,") + QString::fromLatin1(pngBytes.toBase64());

    QThread workerThread;
    auto* worker = new ste::DatabaseWorker();
    worker->moveToThread(&workerThread);
    QObject::connect(&workerThread, &QThread::finished, worker, &QObject::deleteLater);
    workerThread.start();

    QSignalSpy openedSpy(worker, &ste::DatabaseWorker::databaseOpened);
    QSignalSpy treeSpy(worker, &ste::DatabaseWorker::treeNodesUpdated);
    QMetaObject::invokeMethod(
        worker,
        [worker, dbPath]() { worker->openDatabase(dbPath, makePassphrase("rich-pass-123"), 30); },
        Qt::QueuedConnection);
    QVERIFY(openedSpy.wait(5000));
    QVERIFY(openedSpy.at(0).at(0).toBool());

    QMetaObject::invokeMethod(
        worker, [worker]() { worker->createNode(std::nullopt, 0, QStringLiteral("Rich Note")); },
        Qt::QueuedConnection);
    QVERIFY(treeSpy.wait(5000));
    const auto activeNodes = treeSpy.at(0).at(0).value<std::vector<ste::NodeMeta>>();
    QVERIFY(!activeNodes.empty());
    const ste::NodeId nodeId = activeNodes.front().id;

    ste::MainWindow window;
    window.resize(1024, 640);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    window.bindDatabaseWorker(worker);
    window.setDefaultPasteMode(ste::PasteMode::RichText);
    window.noteEditor()->setPasteNoticeShown(true);

    QSignalSpy contentReadySpy(window.sessionController(),
                               &ste::SessionController::noteContentReady);
    QSignalSpy imageReadySpy(window.sessionController(), &ste::SessionController::imageReady);

    window.sessionController()->selectNode(nodeId);
    QVERIFY(contentReadySpy.wait(5000));

    auto* mixedMime = new QMimeData();
    const QString html =
        QStringLiteral("<p><b>Header</b> text</p>"
                       "<p><img src=\"%1\" alt=\"DataImg\"></p>"
                       "<p><img src=\"%2\" alt=\"LocalImg\"></p>"
                       "<p><img src=\"https://evil.invalid/blocked.png\" alt=\"Remote\"></p>")
            .arg(dataUri, QUrl::fromLocalFile(localFilePath).toString());
    mixedMime->setHtml(html);
    mixedMime->setText(QStringLiteral("Header text"));
    // Simulate Word/LibreOffice/browser placing imageData alongside text/html.
    mixedMime->setImageData(localImg);

    QApplication::clipboard()->setMimeData(mixedMime);
    window.noteEditor()->paste();

    // Wait for both embedded images to flow through ImagePipeline (WebP) and SQLCipher.
    QTRY_COMPARE_WITH_TIMEOUT(imageReadySpy.count(), 2, 5000);

    const QString finalHtml = window.noteEditor()->toLogicalHtml();
    QVERIFY(window.noteEditor()->toPlainText().contains(QStringLiteral("Header text")));
    QVERIFY(!finalHtml.contains(QStringLiteral("evil.invalid")));
    QVERIFY(!finalHtml.contains(QStringLiteral("data:image/")));
    QVERIFY(!finalHtml.contains(QStringLiteral("file://")));
    QVERIFY(!finalHtml.contains(QStringLiteral("db://img/pending_")));

    const std::vector<ste::ImageId> ids = ste::NoteDocument::extractImageIds(finalHtml);
    QCOMPARE(ids.size(), std::size_t{2});

    // First image (1600x900 dark transparent PNG) must be resized to <= 960x540 with white bg.
    const QImage stored1 = qvariant_cast<QImage>(window.noteEditor()->noteDocument()->resource(
        QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/%1").arg(ids[0]))));
    QCOMPARE(stored1.size(), QSize(960, 540));
    QCOMPARE(stored1.pixelColor(0, 0), QColor(255, 255, 255, 255));

    // Pasting the exact same embedded data URI again must deduplicate via SHA-256.
    auto* repeatMime = new QMimeData();
    repeatMime->setHtml(QStringLiteral("<p>Repeat <img src=\"%1\"></p>").arg(dataUri));
    repeatMime->setText(QStringLiteral("Repeat"));
    QApplication::clipboard()->setMimeData(repeatMime);
    window.noteEditor()->paste();
    QTRY_COMPARE_WITH_TIMEOUT(imageReadySpy.count(), 3, 5000);
    QCOMPARE(imageReadySpy.at(2).at(2).value<ste::ImageId>(), ids[0]);

    window.bindDatabaseWorker(nullptr);
    QMetaObject::invokeMethod(
        worker, [worker]() { worker->closeDatabase(false, 0, QString{}); },
        Qt::BlockingQueuedConnection);
    workerThread.quit();
    workerThread.wait();
}

QTEST_MAIN(TestImageInsertion)
#include "test_image_insertion.moc"
