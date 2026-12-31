#include "app/SessionController.h"
#include "persistence/DatabaseRepository.h"
#include "persistence/DatabaseWorker.h"
#include "persistence/SqliteConnection.h"
#include "services/DatabaseExporter.h"
#include "services/PdfExporter.h"
#include "ui/MainToolbar.h"
#include "ui/MainWindow.h"
#include "ui/NoteDocument.h"
#include "ui/NoteEditor.h"
#include "utils/PlatformFs.h"
#include "utils/SecureBuffer.h"

#include <QAction>
#include <QColor>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QMetaObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFragment>
#include <QTextImageFormat>
#include <QThread>
#include <QUrl>

#include <cmath>
#include <memory>

namespace {

double linearize(double c) {
    return (c <= 0.03928) ? (c / 12.92) : std::pow((c + 0.055) / 1.055, 2.4);
}

double luminance(const QColor& c) {
    return 0.2126 * linearize(static_cast<double>(c.redF())) +
           0.7152 * linearize(static_cast<double>(c.greenF())) +
           0.0722 * linearize(static_cast<double>(c.blueF()));
}

std::shared_ptr<ste::SecureBuffer> makePassphrase(const char* text) {
    auto buf = std::make_shared<ste::SecureBuffer>();
    buf->assign(text);
    return buf;
}

} // namespace

class TestExporters : public QObject {
    Q_OBJECT

private slots:
    void pdfExporterConvertsColorsWithoutMutatingSource();
    void pdfExporterExportsValidPdfWithEmbeddedImage();
    void pdfExporterInvalidPathLeavesNoTmpFile();
    void databaseExporterRejectsSelfOverwriteAndCopiesAtomically();
    void databaseWorkerCheckpointsWalAndExportsEncryptedDb();
    void databaseWorkerSaveDatabaseAsEncryptedAndUnencrypted();
    void mainWindowWiresPdfAndDatabaseExportActions();
};

void TestExporters::pdfExporterConvertsColorsWithoutMutatingSource() {
    ste::NoteDocument sourceDoc;
    QTextCursor cursor(&sourceDoc);

    // 1. White text on dark highlight (dark-theme style).
    QTextCharFormat whiteOnDarkFmt;
    whiteOnDarkFmt.setForeground(QColor(0xF5, 0xF5, 0xF5));
    whiteOnDarkFmt.setBackground(QColor(0x3B, 0x2F, 0x00));
    cursor.insertText(QStringLiteral("White text"), whiteOnDarkFmt);

    // 2. Light cyan chromatic text.
    QTextCharFormat lightCyanFmt;
    lightCyanFmt.setForeground(QColor(0x80, 0xFF, 0xFF));
    cursor.insertText(QStringLiteral(" Cyan"), lightCyanFmt);

    // 3. Already dark crimson text (should stay dark).
    QTextCharFormat darkRedFmt;
    darkRedFmt.setForeground(QColor(0x8B, 0x00, 0x00));
    cursor.insertText(QStringLiteral(" Crimson"), darkRedFmt);

    std::unique_ptr<QTextDocument> printable = ste::PdfExporter::prepareDocumentForPdf(sourceDoc);
    QVERIFY(printable != nullptr);

    // Verify sourceDoc was NOT mutated.
    {
        QTextBlock srcBlock = sourceDoc.begin();
        auto it = srcBlock.begin();
        QVERIFY(!it.atEnd());
        QCOMPARE(it.fragment().charFormat().foreground().color(), QColor(0xF5, 0xF5, 0xF5));
        QCOMPARE(it.fragment().charFormat().background().color(), QColor(0x3B, 0x2F, 0x00));
        ++it;
        QVERIFY(!it.atEnd());
        QCOMPARE(it.fragment().charFormat().foreground().color(), QColor(0x80, 0xFF, 0xFF));
    }

    // Verify cloned document has dark, high-contrast foregrounds and light pastel highlight.
    {
        QTextBlock dstBlock = printable->begin();
        auto it = dstBlock.begin();
        QVERIFY(!it.atEnd());
        const QColor adaptedWhite = it.fragment().charFormat().foreground().color();
        const QColor adaptedHighlight = it.fragment().charFormat().background().color();
        QVERIFY2(luminance(adaptedWhite) <= 0.19,
                 "White text should be darkened for white paper legibility.");
        QVERIFY2(luminance(adaptedHighlight) >= 0.65,
                 "Dark highlight should be lightened to a readable pastel on white paper.");

        ++it;
        QVERIFY(!it.atEnd());
        const QColor adaptedCyan = it.fragment().charFormat().foreground().color();
        QVERIFY2(luminance(adaptedCyan) <= 0.19,
                 "Light cyan text should be darkened for white paper legibility.");

        ++it;
        QVERIFY(!it.atEnd());
        const QColor adaptedDarkRed = it.fragment().charFormat().foreground().color();
        QCOMPARE(adaptedDarkRed, QColor(0x8B, 0x00, 0x00));
    }
}

void TestExporters::pdfExporterExportsValidPdfWithEmbeddedImage() {
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    ste::NoteDocument doc;
    QImage sampleImg(64, 48, QImage::Format_RGB32);
    sampleImg.fill(QColor(0x20, 0x70, 0xC0));
    doc.registerDecodedImage(42, sampleImg);

    QTextCursor cursor(&doc);
    QTextCharFormat headingFmt;
    headingFmt.setFontPointSize(16.0);
    headingFmt.setFontWeight(QFont::Bold);
    headingFmt.setForeground(QColor(0xEE, 0xEE, 0xEE));
    cursor.insertText(QStringLiteral("Export Title\n"), headingFmt);

    QTextImageFormat imgFmt;
    imgFmt.setName(QStringLiteral("db://img/42"));
    imgFmt.setWidth(64);
    imgFmt.setHeight(48);
    cursor.insertImage(imgFmt);

    // Verify prepareDocumentForPdf preserves the db://img/42 resource.
    std::unique_ptr<QTextDocument> printable = ste::PdfExporter::prepareDocumentForPdf(doc);
    QVERIFY(printable != nullptr);
    const QVariant clonedRes =
        printable->resource(QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/42")));
    QVERIFY(!clonedRes.isNull());
    QCOMPARE(qvariant_cast<QImage>(clonedRes).size(), QSize(64, 48));

    const QString pdfPath = tmpDir.filePath(QStringLiteral("note.pdf"));
    const ste::Result<bool> res = ste::PdfExporter::exportNodeToPdf(doc, pdfPath);
    QVERIFY2(res.ok(), qPrintable(res.error));

    QFile outFile(pdfPath);
    QVERIFY(outFile.exists());
    QVERIFY(outFile.size() > 200);
    QVERIFY(outFile.open(QIODevice::ReadOnly));
    QCOMPARE(outFile.read(5), QByteArray("%PDF-"));
    outFile.close();

    QVERIFY(!QFile::exists(pdfPath + QStringLiteral(".tmp")));
}

void TestExporters::pdfExporterInvalidPathLeavesNoTmpFile() {
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    QTextDocument doc;
    doc.setPlainText(QStringLiteral("Hello PDF"));

    const QString invalidPath = tmpDir.filePath(QStringLiteral("missing_dir/out.pdf"));
    const ste::Result<bool> res = ste::PdfExporter::exportNodeToPdf(doc, invalidPath);
    QVERIFY(!res.ok());
    QVERIFY(!QFile::exists(invalidPath));
    QVERIFY(!QFile::exists(invalidPath + QStringLiteral(".tmp")));
}

void TestExporters::databaseExporterRejectsSelfOverwriteAndCopiesAtomically() {
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    const QString srcPath = tmpDir.filePath(QStringLiteral("source.db"));
    {
        QFile f(srcPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("encrypted-db-payload-1234567890");
        f.close();
    }

    // Reject self-overwrite (same path).
    const ste::Result<bool> selfRes = ste::DatabaseExporter::exportDatabase(srcPath, srcPath);
    QVERIFY(!selfRes.ok());

    // Valid atomic copy.
    const QString dstPath = tmpDir.filePath(QStringLiteral("exported.db"));
    const ste::Result<bool> copyRes = ste::DatabaseExporter::exportDatabase(srcPath, dstPath);
    QVERIFY2(copyRes.ok(), qPrintable(copyRes.error));
    QVERIFY(!QFile::exists(dstPath + QStringLiteral(".tmp")));

    QFile dstFile(dstPath);
    QVERIFY(dstFile.open(QIODevice::ReadOnly));
    QCOMPARE(dstFile.readAll(), QByteArray("encrypted-db-payload-1234567890"));
    dstFile.close();

    // Verify owner-only permissions (0600 on POSIX / protected owner-only DACL on Windows).
    QVERIFY(ste::platform_fs::isOwnerOnlyRestricted(dstPath));

    // Verify atomic overwrite when destination already exists (critical for Windows MoveFileExW).
    {
        QFile f(srcPath);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("encrypted-db-payload-updated-v2");
        f.close();
    }
    const ste::Result<bool> overwriteRes = ste::DatabaseExporter::exportDatabase(srcPath, dstPath);
    QVERIFY2(overwriteRes.ok(), qPrintable(overwriteRes.error));
    QVERIFY(!QFile::exists(dstPath + QStringLiteral(".tmp")));
    {
        QFile dstCheck(dstPath);
        QVERIFY(dstCheck.open(QIODevice::ReadOnly));
        QCOMPARE(dstCheck.readAll(), QByteArray("encrypted-db-payload-updated-v2"));
    }
    QVERIFY(ste::platform_fs::isOwnerOnlyRestricted(dstPath));
}

void TestExporters::databaseWorkerCheckpointsWalAndExportsEncryptedDb() {
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    const QString dbPath = tmpDir.filePath(QStringLiteral("vault.db"));
    const QString exportPath = tmpDir.filePath(QStringLiteral("vault-exported.db"));

    QThread workerThread;
    auto* worker = new ste::DatabaseWorker();
    worker->moveToThread(&workerThread);
    QObject::connect(&workerThread, &QThread::finished, worker, &QObject::deleteLater);
    workerThread.start();

    QSignalSpy openedSpy(worker, &ste::DatabaseWorker::databaseOpened);
    QSignalSpy treeSpy(worker, &ste::DatabaseWorker::treeNodesUpdated);
    QSignalSpy savedSpy(worker, &ste::DatabaseWorker::nodeSaved);
    QSignalSpy exportedSpy(worker, &ste::DatabaseWorker::databaseExported);

    auto openPass = makePassphrase("export-secret-passphrase");
    QMetaObject::invokeMethod(
        worker, [worker, dbPath, openPass]() { worker->openDatabase(dbPath, openPass, 30); },
        Qt::QueuedConnection);
    QVERIFY(openedSpy.wait(5000));
    QCOMPARE(openedSpy.at(0).at(0).toBool(), true);

    QMetaObject::invokeMethod(
        worker, [worker]() { worker->createNode(std::nullopt, 0, QStringLiteral("Export Node")); },
        Qt::QueuedConnection);
    QVERIFY(treeSpy.wait(5000));
    const auto nodes = treeSpy.at(0).at(0).value<std::vector<ste::NodeMeta>>();
    QCOMPARE(nodes.size(), static_cast<std::size_t>(1));
    const ste::NodeId nodeId = nodes[0].id;

    // Write content (sits in WAL until checkpointed).
    QMetaObject::invokeMethod(
        worker,
        [worker, nodeId]() {
            worker->saveNodeContent(nodeId, QStringLiteral("<p>Checkpointed WAL content</p>"),
                                    QStringLiteral("Checkpointed WAL content"), {});
        },
        Qt::QueuedConnection);
    QVERIFY(savedSpy.wait(5000));
    QCOMPARE(savedSpy.at(0).at(1).toBool(), true);

    // Export via DatabaseWorker (runs PRAGMA wal_checkpoint(TRUNCATE) + atomic copy).
    QMetaObject::invokeMethod(
        worker, [worker, exportPath]() { worker->exportDatabase(exportPath); },
        Qt::QueuedConnection);
    QVERIFY(exportedSpy.wait(5000));
    QCOMPARE(exportedSpy.at(0).at(0).toBool(), true);
    QCOMPARE(exportedSpy.at(0).at(1).toString(), exportPath);
    QVERIFY(exportedSpy.at(0).at(2).toString().isEmpty());

    // Self-overwrite via worker should fail cleanly.
    exportedSpy.clear();
    QMetaObject::invokeMethod(
        worker, [worker, dbPath]() { worker->exportDatabase(dbPath); }, Qt::QueuedConnection);
    QVERIFY(exportedSpy.wait(5000));
    QCOMPARE(exportedSpy.at(0).at(0).toBool(), false);

    QMetaObject::invokeMethod(
        worker, [worker]() { worker->closeDatabase(false, 0, QString{}); },
        Qt::BlockingQueuedConnection);
    workerThread.quit();
    QVERIFY(workerThread.wait(5000));

    // Verify exported DB opens with original passphrase, passes quick_check, and has WAL content.
    {
        ste::SqliteConnection verifyConn;
        ste::SecureBuffer pass;
        pass.assign("export-secret-passphrase");
        const auto openRes = verifyConn.open(exportPath, pass);
        QVERIFY2(openRes.ok(), qPrintable(openRes.error));
        const auto checkRes = verifyConn.runQuickCheck();
        QVERIFY2(checkRes.ok(), qPrintable(checkRes.error));

        ste::DatabaseRepository verifyRepo(verifyConn);
        const auto activeRes = verifyRepo.loadAllActiveNodes();
        QVERIFY2(activeRes.ok(), qPrintable(activeRes.error));
        QCOMPARE(activeRes.value->size(), static_cast<std::size_t>(1));
        QCOMPARE(activeRes.value->at(0).title, QStringLiteral("Export Node"));

        const auto contentRes = verifyRepo.loadNodeContent(nodeId);
        QVERIFY2(contentRes.ok(), qPrintable(contentRes.error));
        QCOMPARE(contentRes.value->plainText, QStringLiteral("Checkpointed WAL content"));
    }

    // Verify exported DB fails to open with wrong passphrase.
    {
        ste::SqliteConnection badConn;
        ste::SecureBuffer wrongPass;
        wrongPass.assign("wrong-passphrase");
        const auto openRes = badConn.open(exportPath, wrongPass);
        QVERIFY(!openRes.ok());
    }
}

void TestExporters::databaseWorkerSaveDatabaseAsEncryptedAndUnencrypted() {
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    const QString encSrcPath = tmpDir.filePath(QStringLiteral("enc-src.db"));
    const QString plainOutPath = tmpDir.filePath(QStringLiteral("plain-out.db"));
    const QString reencOutPath = tmpDir.filePath(QStringLiteral("reenc-out.db"));
    const QString encFromPlainPath = tmpDir.filePath(QStringLiteral("enc-from-plain.db"));

    QThread workerThread;
    auto* worker = new ste::DatabaseWorker();
    worker->moveToThread(&workerThread);
    QObject::connect(&workerThread, &QThread::finished, worker, &QObject::deleteLater);
    workerThread.start();

    QSignalSpy openedSpy(worker, &ste::DatabaseWorker::databaseOpened);
    QSignalSpy treeSpy(worker, &ste::DatabaseWorker::treeNodesUpdated);
    QSignalSpy savedSpy(worker, &ste::DatabaseWorker::nodeSaved);
    QSignalSpy exportedSpy(worker, &ste::DatabaseWorker::databaseExported);

    // 1. Open encrypted source DB and create a note.
    auto srcPass = makePassphrase("orig-pass-1");
    QMetaObject::invokeMethod(
        worker, [worker, encSrcPath, srcPass]() { worker->openDatabase(encSrcPath, srcPass, 30); },
        Qt::QueuedConnection);
    QVERIFY(openedSpy.wait(5000));
    QCOMPARE(openedSpy.at(0).at(0).toBool(), true);

    QMetaObject::invokeMethod(
        worker, [worker]() { worker->createNode(std::nullopt, 0, QStringLiteral("Quantum Note")); },
        Qt::QueuedConnection);
    QVERIFY(treeSpy.wait(5000));
    const ste::NodeId nodeId = treeSpy.at(0).at(0).value<std::vector<ste::NodeMeta>>()[0].id;

    QMetaObject::invokeMethod(
        worker,
        [worker, nodeId]() {
            worker->saveNodeContent(nodeId, QStringLiteral("<p>Superposition content</p>"),
                                    QStringLiteral("Superposition content"), {});
        },
        Qt::QueuedConnection);
    QVERIFY(savedSpy.wait(5000));

    // 2. Save As WITHOUT password from encrypted DB.
    QMetaObject::invokeMethod(
        worker, [worker, plainOutPath]() { worker->saveDatabaseAs(plainOutPath, nullptr); },
        Qt::QueuedConnection);
    QVERIFY(exportedSpy.wait(5000));
    QCOMPARE(exportedSpy.at(0).at(0).toBool(), true);
    QVERIFY(!ste::SqliteConnection::isEncryptedDatabaseFile(plainOutPath));

    // 3. Save As WITH new password from encrypted DB.
    exportedSpy.clear();
    auto newPass = makePassphrase("brand-new-pass");
    QMetaObject::invokeMethod(
        worker,
        [worker, reencOutPath, newPass]() { worker->saveDatabaseAs(reencOutPath, newPass); },
        Qt::QueuedConnection);
    QVERIFY(exportedSpy.wait(5000));
    QCOMPARE(exportedSpy.at(0).at(0).toBool(), true);
    QVERIFY(ste::SqliteConnection::isEncryptedDatabaseFile(reencOutPath));

    // 4. Open plaintext copy, then Save As WITH password.
    openedSpy.clear();
    QMetaObject::invokeMethod(
        worker, [worker, plainOutPath]() { worker->openDatabase(plainOutPath, nullptr, 30); },
        Qt::QueuedConnection);
    QVERIFY(openedSpy.wait(5000));
    QCOMPARE(openedSpy.at(0).at(0).toBool(), true);

    exportedSpy.clear();
    auto plainToEncPass = makePassphrase("plain-to-enc");
    QMetaObject::invokeMethod(
        worker,
        [worker, encFromPlainPath, plainToEncPass]() {
            worker->saveDatabaseAs(encFromPlainPath, plainToEncPass);
        },
        Qt::QueuedConnection);
    QVERIFY(exportedSpy.wait(5000));
    QCOMPARE(exportedSpy.at(0).at(0).toBool(), true);
    QVERIFY(ste::SqliteConnection::isEncryptedDatabaseFile(encFromPlainPath));

    QMetaObject::invokeMethod(
        worker, [worker]() { worker->closeDatabase(false, 0, QString{}); },
        Qt::BlockingQueuedConnection);
    workerThread.quit();
    QVERIFY(workerThread.wait(5000));

    // Verify plaintext export has intact content and working FTS5.
    {
        ste::SqliteConnection conn;
        QVERIFY(conn.openUnencrypted(plainOutPath).ok());
        ste::DatabaseRepository repo(conn);
        const auto content = repo.loadNodeContent(nodeId);
        QVERIFY(content.ok());
        QCOMPARE(content.value->plainText, QStringLiteral("Superposition content"));
        const auto hits = repo.searchFts(QStringLiteral("Superposition"));
        QVERIFY(hits.ok());
        QCOMPARE(hits.value->size(), static_cast<std::size_t>(1));
    }

    // Verify re-encrypted export opens with new password and fails with old password.
    {
        ste::SqliteConnection bad;
        ste::SecureBuffer oldKey;
        oldKey.assign("orig-pass-1");
        QVERIFY(!bad.open(reencOutPath, oldKey).ok());

        ste::SqliteConnection good;
        ste::SecureBuffer newKey;
        newKey.assign("brand-new-pass");
        QVERIFY(good.open(reencOutPath, newKey).ok());
        ste::DatabaseRepository repo(good);
        const auto hits = repo.searchFts(QStringLiteral("Superposition"));
        QVERIFY(hits.ok());
        QCOMPARE(hits.value->size(), static_cast<std::size_t>(1));
    }

    // Verify plaintext-to-encrypted export is encrypted and intact.
    {
        ste::SqliteConnection good;
        ste::SecureBuffer key;
        key.assign("plain-to-enc");
        QVERIFY(good.open(encFromPlainPath, key).ok());
        ste::DatabaseRepository repo(good);
        const auto content = repo.loadNodeContent(nodeId);
        QVERIFY(content.ok());
        QCOMPARE(content.value->plainText, QStringLiteral("Superposition content"));
    }
}

void TestExporters::mainWindowWiresPdfAndDatabaseExportActions() {
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    const QString dbPath = tmpDir.filePath(QStringLiteral("ui-vault.db"));
    const QString pdfExportPath = tmpDir.filePath(QStringLiteral("ui-note.pdf"));
    const QString dbExportPath = tmpDir.filePath(QStringLiteral("ui-exported.db"));

    QThread workerThread;
    auto* worker = new ste::DatabaseWorker();
    worker->moveToThread(&workerThread);
    QObject::connect(&workerThread, &QThread::finished, worker, &QObject::deleteLater);
    workerThread.start();

    ste::MainWindow window;
    window.bindDatabaseWorker(worker);

    QSignalSpy openedSpy(worker, &ste::DatabaseWorker::databaseOpened);
    QSignalSpy treeSpy(worker, &ste::DatabaseWorker::treeNodesUpdated);
    QSignalSpy contentReadySpy(window.sessionController(),
                               &ste::SessionController::noteContentReady);

    auto openPass = makePassphrase("ui-export-pass");
    QMetaObject::invokeMethod(
        worker, [worker, dbPath, openPass]() { worker->openDatabase(dbPath, openPass, 30); },
        Qt::QueuedConnection);
    QVERIFY(openedSpy.wait(5000));
    QCOMPARE(openedSpy.at(0).at(0).toBool(), true);

    QMetaObject::invokeMethod(
        worker, [worker]() { worker->createNode(std::nullopt, 0, QStringLiteral("UI Note")); },
        Qt::QueuedConnection);
    QVERIFY(treeSpy.wait(5000));
    QVERIFY(contentReadySpy.wait(5000));

    // Edit the active document without saving yet (dirty state).
    window.noteEditor()->setPlainText(QStringLiteral("Unsaved text flushed before export"));
    QVERIFY(window.sessionController()->isDirty());

    // 1. Trigger PDF export via MainToolbar action.
    QSignalSpy pdfSpy(&window, &ste::MainWindow::pdfExportCompleted);
    window.setSaveFileCallback(
        [pdfExportPath](const QString&, const QString&, const QString&) { return pdfExportPath; });
    window.mainToolbar()->exportPdfAction()->trigger();
    QCOMPARE(pdfSpy.count(), 1);
    QCOMPARE(pdfSpy.at(0).at(0).toBool(), true);
    QCOMPARE(pdfSpy.at(0).at(1).toString(), pdfExportPath);
    QVERIFY(QFileInfo(pdfExportPath).size() > 100);

    // 2. Trigger DB export via MainToolbar action — must flush pending edit before export.
    QSignalSpy dbSpy(&window, &ste::MainWindow::databaseExportCompleted);
    window.setSaveFileCallback(
        [dbExportPath](const QString&, const QString&, const QString&) { return dbExportPath; });
    window.mainToolbar()->exportDatabaseAction()->trigger();
    QVERIFY(dbSpy.wait(5000));
    QCOMPARE(dbSpy.at(0).at(0).toBool(), true);
    QCOMPARE(dbSpy.at(0).at(1).toString(), dbExportPath);

    QMetaObject::invokeMethod(
        worker, [worker]() { worker->closeDatabase(false, 0, QString{}); },
        Qt::BlockingQueuedConnection);
    workerThread.quit();
    QVERIFY(workerThread.wait(5000));

    // Verify the flushed edit is present in the exported database.
    ste::SqliteConnection verifyConn;
    ste::SecureBuffer pass;
    pass.assign("ui-export-pass");
    const auto openRes = verifyConn.open(dbExportPath, pass);
    QVERIFY2(openRes.ok(), qPrintable(openRes.error));
    ste::DatabaseRepository verifyRepo(verifyConn);
    const auto nodesRes = verifyRepo.loadAllActiveNodes();
    QVERIFY2(nodesRes.ok(), qPrintable(nodesRes.error));
    QCOMPARE(nodesRes.value->size(), static_cast<std::size_t>(1));
    const auto contentRes = verifyRepo.loadNodeContent(nodesRes.value->at(0).id);
    QVERIFY2(contentRes.ok(), qPrintable(contentRes.error));
    QCOMPARE(contentRes.value->plainText, QStringLiteral("Unsaved text flushed before export"));
}

QTEST_MAIN(TestExporters)
#include "test_exporters.moc"
