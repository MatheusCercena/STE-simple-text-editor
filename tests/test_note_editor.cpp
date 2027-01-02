#include "models/NodeTreeModel.h"
#include "ui/MainWindow.h"
#include "ui/NoteDocument.h"
#include "ui/NoteEditor.h"
#include "utils/FontRegistry.h"

#include <QAbstractTextDocumentLayout>
#include <QColor>
#include <QFont>
#include <QImage>
#include <QMimeData>
#include <QPalette>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextCursor>
#include <QTextImageFormat>
#include <QUrl>
#include <QWheelEvent>
#include <QtTest>

#include <vector>

namespace {

// Thin subclass exposing protected loadResource() for direct unit testing.
class TestableNoteDocument : public ste::NoteDocument {
public:
    using ste::NoteDocument::loadResource;
    using ste::NoteDocument::NoteDocument;
};

// Thin subclass exposing protected insertFromMimeData() for direct unit testing.
class TestableNoteEditor : public ste::NoteEditor {
public:
    using ste::NoteEditor::insertFromMimeData;
    using ste::NoteEditor::NoteEditor;
};

QImage makeSolidImage(int width, int height, const QColor& color) {
    QImage image(width, height, QImage::Format_ARGB32);
    image.fill(color);
    return image;
}

void verifyAllBlocksHaveDefaultLineSpacing(const QTextDocument& doc, const char* stage) {
    int count = 0;
    for (QTextBlock block = doc.begin(); block.isValid(); block = block.next()) {
        const QTextBlockFormat fmt = block.blockFormat();
        QVERIFY2(fmt.lineHeightType() == QTextBlockFormat::ProportionalHeight,
                 qPrintable(QStringLiteral("%1 block %2 lineHeightType=%3")
                                .arg(QLatin1StringView(stage))
                                .arg(block.blockNumber())
                                .arg(fmt.lineHeightType())));
        QVERIFY2(
            qFuzzyCompare(fmt.lineHeight(), static_cast<qreal>(ste::kDefaultLineHeightPercent)),
            qPrintable(QStringLiteral("%1 block %2 lineHeight=%3")
                           .arg(QLatin1StringView(stage))
                           .arg(block.blockNumber())
                           .arg(fmt.lineHeight())));
        ++count;
    }
    QVERIFY(count >= 1);
}

} // namespace

class TestNoteEditor : public QObject {
    Q_OBJECT

private slots:
    void curatedFontRegistryFollowsAdr0006();
    void loadFontsFromMissingOrEmptyDirectoryReturnsZero();
    void noteDocumentBlocksExternalSchemesAndServesCachedImages();
    void noteDocumentEvictsDecodedImagesByByteLimit();
    void noteDocumentEnforces125PercentLineSpacing();
    void noteDocumentRemovesExtraSpaceBelowInlineImages();
    void noteEditorDefaultsAndZoomClampingWithTenPercentSteps();
    void noteEditorCtrlWheelZoomAndEnterExtendsDocument();
    void noteEditorJumpToBlockAndSafePlainTextPaste();
    void noteEditorClickPastEndOfLineMovesCaretToEnd();
    void undoRedoIsScopedToActiveDocumentAndExcludesSidebarTree();
};

void TestNoteEditor::curatedFontRegistryFollowsAdr0006() {
    const auto& fonts = ste::FontRegistry::curatedFonts();
    QCOMPARE(fonts.size(), static_cast<std::size_t>(3));

    const QStringList expectedPrimary = {
        QStringLiteral("Noto Sans"),
        QStringLiteral("Noto Serif"),
        QStringLiteral("Noto Sans Mono"),
    };
    QCOMPARE(ste::FontRegistry::primaryFamilyNames(), expectedPrimary);

    // Sans-serif default with DejaVu and generic fallbacks.
    const QFont sans = ste::FontRegistry::defaultFont();
    QCOMPARE(sans.pointSize(), 11);
    QCOMPARE(sans.families(),
             (QStringList{QStringLiteral("Noto Sans"), QStringLiteral("DejaVu Sans"),
                          QStringLiteral("sans-serif")}));

    // Serif fallback chain.
    const QFont serif = ste::FontRegistry::createFont(ste::FontCategory::Serif);
    QCOMPARE(serif.pointSize(), 11);
    QCOMPARE(serif.families(),
             (QStringList{QStringLiteral("Noto Serif"), QStringLiteral("DejaVu Serif"),
                          QStringLiteral("serif")}));

    // Monospace fallback chain.
    const QFont mono = ste::FontRegistry::createFont(ste::FontCategory::Monospace);
    QCOMPARE(mono.pointSize(), 11);
    QVERIFY(mono.fixedPitch());
    QCOMPARE(mono.families(),
             (QStringList{QStringLiteral("Noto Sans Mono"), QStringLiteral("DejaVu Sans Mono"),
                          QStringLiteral("monospace")}));

    // Cursive must not exist in the curated registry.
    QVERIFY(!ste::FontRegistry::findSpecByFamily(QStringLiteral("cursive")).has_value());
    QVERIFY(ste::FontRegistry::findSpecByFamily(QStringLiteral("DejaVu Sans Mono")).has_value());
    QVERIFY(ste::FontRegistry::findSpecByFamily(QStringLiteral("noto serif")).has_value());
}

void TestNoteEditor::loadFontsFromMissingOrEmptyDirectoryReturnsZero() {
    QCOMPARE(ste::FontRegistry::loadFontsFromDirectory(QString()), 0);
    QCOMPARE(ste::FontRegistry::loadFontsFromDirectory(
                 QStringLiteral("/nonexistent/ste_missing_fonts_dir")),
             0);

    QTemporaryDir emptyDir;
    QVERIFY(emptyDir.isValid());
    QCOMPARE(ste::FontRegistry::loadFontsFromDirectory(emptyDir.path()), 0);
}

void TestNoteEditor::noteDocumentBlocksExternalSchemesAndServesCachedImages() {
    TestableNoteDocument doc;
    QSignalSpy requestSpy(&doc, &ste::NoteDocument::imageRequested);

    const QList<QUrl> blockedUrls = {
        QUrl(QStringLiteral("http://example.com/a.png")),
        QUrl(QStringLiteral("https://example.com/a.png")),
        QUrl(QStringLiteral("file:///etc/passwd")),
        QUrl(QStringLiteral("ftp://example.com/a.webp")),
        QUrl(QStringLiteral("data:image/png;base64,AAAA")),
        QUrl(QStringLiteral("qrc:/icons/test.png")),
        QUrl(QStringLiteral("db://other/42")),
        QUrl(QStringLiteral("db://img/notanumber")),
        QUrl(QStringLiteral("db://img/42?query=1")),
        QUrl(QStringLiteral("db://img/42#frag")),
    };

    for (const QUrl& url : blockedUrls) {
        const QVariant res = doc.loadResource(QTextDocument::ImageResource, url);
        QVERIFY2(!res.isValid(),
                 qPrintable(QStringLiteral("URL was not blocked: ") + url.toString()));
    }
    QCOMPARE(requestSpy.count(), 0);

    // Non-image resource types are blocked even with db://img/... scheme.
    QVERIFY(!doc.loadResource(QTextDocument::StyleSheetResource, QUrl(QStringLiteral("db://img/1")))
                 .isValid());
    QCOMPARE(requestSpy.count(), 0);

    // Valid uncached image URL emits imageRequested(id) and returns empty variant.
    const QVariant missing =
        doc.loadResource(QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/42")));
    QVERIFY(!missing.isValid());
    QCOMPARE(requestSpy.count(), 1);
    QCOMPARE(requestSpy.at(0).at(0).value<ste::ImageId>(), static_cast<ste::ImageId>(42));

    // Cached decoded image is served directly without re-emitting imageRequested.
    const QImage red = makeSolidImage(4, 4, Qt::red);
    doc.registerDecodedImage(42, red);
    const QVariant hit =
        doc.loadResource(QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/42")));
    QVERIFY(hit.isValid());
    QCOMPARE(hit.value<QImage>(), red);
    QCOMPARE(requestSpy.count(), 1);

    // Pending image token is served under db://img/pending/<token>.
    const QImage blue = makeSolidImage(2, 2, Qt::blue);
    doc.registerPendingImage(7, blue);
    const QVariant pendingHit =
        doc.loadResource(QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/pending/7")));
    QVERIFY(pendingHit.isValid());
    QCOMPARE(pendingHit.value<QImage>(), blue);

    // Clearing cache drops both decoded and pending images.
    doc.clearImageCache();
    QVERIFY(
        !doc.loadResource(QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/pending/7")))
             .isValid());
    QVERIFY(!doc.loadResource(QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/42")))
                 .isValid());
    QCOMPARE(requestSpy.count(), 2);
}

void TestNoteEditor::noteDocumentEvictsDecodedImagesByByteLimit() {
    TestableNoteDocument doc;
    const QImage img = makeSolidImage(4, 4, Qt::green); // 4 * 4 * 4 = 64 bytes
    const std::size_t imgBytes = static_cast<std::size_t>(img.sizeInBytes());
    QVERIFY(imgBytes > 0);

    doc.setImageCacheLimitBytes(imgBytes * 2);
    doc.registerDecodedImage(1, img);
    doc.registerDecodedImage(2, img);

    // Touch image 1 so image 2 becomes least recently used.
    QVERIFY(doc.loadResource(QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/1")))
                .isValid());

    doc.registerDecodedImage(3, img); // Evicts image 2.

    QSignalSpy requestSpy(&doc, &ste::NoteDocument::imageRequested);
    QVERIFY(doc.loadResource(QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/1")))
                .isValid());
    QVERIFY(doc.loadResource(QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/3")))
                .isValid());
    QCOMPARE(requestSpy.count(), 0);

    QVERIFY(!doc.loadResource(QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/2")))
                 .isValid());
    QCOMPARE(requestSpy.count(), 1);
    QCOMPARE(requestSpy.at(0).at(0).value<ste::ImageId>(), static_cast<ste::ImageId>(2));
}

void TestNoteEditor::noteDocumentEnforces125PercentLineSpacing() {
    ste::NoteDocument doc;
    QVERIFY(!doc.isModified());
    QVERIFY(!doc.isUndoAvailable());
    verifyAllBlocksHaveDefaultLineSpacing(doc, "initial");

    doc.setPlainText(QStringLiteral("Line 1\nLine 2\nLine 3"));
    verifyAllBlocksHaveDefaultLineSpacing(doc, "setPlainText");

    doc.setHtml(QStringLiteral("<p>First</p><h1>Heading</h1><p>Last</p>"));
    verifyAllBlocksHaveDefaultLineSpacing(doc, "setHtml");

    doc.setHtml(QStringLiteral("<h1 style=\"line-height:100%\">Single</h1>"));
    verifyAllBlocksHaveDefaultLineSpacing(doc, "setHtmlSingle");

    doc.clear();
    verifyAllBlocksHaveDefaultLineSpacing(doc, "clear");
}

void TestNoteEditor::noteDocumentRemovesExtraSpaceBelowInlineImages() {
    ste::NoteDocument doc;
    doc.setTextWidth(600);

    const QImage tallImg = makeSolidImage(400, 540, Qt::red);
    doc.addResource(QTextDocument::ImageResource, QUrl(QStringLiteral("db://img/1")), tallImg);

    QTextCursor cursor(&doc);
    cursor.insertText(QStringLiteral("Line above image"));
    cursor.insertBlock();
    const int imagePos = cursor.position();
    QTextImageFormat imgFmt;
    imgFmt.setName(QStringLiteral("db://img/1"));
    imgFmt.setWidth(400);
    imgFmt.setHeight(540);
    cursor.insertImage(imgFmt);
    cursor.insertBlock();
    cursor.insertText(QStringLiteral("Line below image"));

    QAbstractTextDocumentLayout* layout = doc.documentLayout();
    (void)layout->documentSize();

    const QTextBlock aboveBlock = doc.findBlockByNumber(0);
    const QTextBlock imgBlock = doc.findBlockByNumber(1);
    const QTextBlock belowBlock = doc.findBlockByNumber(2);

    QCOMPARE(aboveBlock.blockFormat().lineHeightType(), QTextBlockFormat::ProportionalHeight);
    QVERIFY(qFuzzyCompare(aboveBlock.blockFormat().lineHeight(),
                          static_cast<qreal>(ste::kDefaultLineHeightPercent)));

    QCOMPARE(imgBlock.blockFormat().lineHeightType(), QTextBlockFormat::LineDistanceHeight);
    QVERIFY(qFuzzyCompare(imgBlock.blockFormat().lineHeight(), 5.0));

    QCOMPARE(belowBlock.blockFormat().lineHeightType(), QTextBlockFormat::ProportionalHeight);
    QVERIFY(qFuzzyCompare(belowBlock.blockFormat().lineHeight(),
                          static_cast<qreal>(ste::kDefaultLineHeightPercent)));

    const QRectF imgRect = layout->blockBoundingRect(imgBlock);
    const QRectF belowRect = layout->blockBoundingRect(belowBlock);
    const qreal gapBelow = belowRect.top() - imgRect.bottom();
    QVERIFY2(
        gapBelow <= 6.0 && gapBelow >= 0.0,
        qPrintable(QStringLiteral("Expected compact gap below image, got %1px").arg(gapBelow)));

    // Pressing Enter at the end of an image block creates a text-only block with 125% spacing.
    cursor.setPosition(imgBlock.position() + imgBlock.length() - 1);
    cursor.insertBlock();
    const QTextBlock newTextBlock = cursor.block();
    QCOMPARE(newTextBlock.blockFormat().lineHeightType(), QTextBlockFormat::ProportionalHeight);
    QVERIFY(qFuzzyCompare(newTextBlock.blockFormat().lineHeight(),
                          static_cast<qreal>(ste::kDefaultLineHeightPercent)));

    // Deleting the image restores 125% ProportionalHeight on the previously image-bearing block.
    cursor.setPosition(imagePos);
    cursor.deleteChar();
    const QTextBlock restoredBlock = doc.findBlockByNumber(1);
    QCOMPARE(restoredBlock.blockFormat().lineHeightType(), QTextBlockFormat::ProportionalHeight);
    QVERIFY(qFuzzyCompare(restoredBlock.blockFormat().lineHeight(),
                          static_cast<qreal>(ste::kDefaultLineHeightPercent)));
}

void TestNoteEditor::noteEditorDefaultsAndZoomClampingWithTenPercentSteps() {
    ste::NoteEditor editor;
    QCOMPARE(editor.zoomPercent(), 100);
    QCOMPARE(editor.font().pointSizeF(), 11.0);
    QCOMPARE(editor.font().families(),
             (QStringList{QStringLiteral("Noto Sans"), QStringLiteral("DejaVu Sans"),
                          QStringLiteral("sans-serif")}));
    QCOMPARE(editor.palette().color(QPalette::Base), QColor(Qt::black));
    QCOMPARE(editor.palette().color(QPalette::Window), QColor(Qt::black));
    QCOMPARE(editor.palette().color(QPalette::Text), QColor(Qt::white));

    QSignalSpy zoomSpy(&editor, &ste::NoteEditor::zoomPercentChanged);

    editor.zoomInStep();
    QCOMPARE(editor.zoomPercent(), 110);
    QVERIFY(qFuzzyCompare(editor.font().pointSizeF(), 12.1));

    editor.zoomOutStep();
    QCOMPARE(editor.zoomPercent(), 100);
    QVERIFY(qFuzzyCompare(editor.font().pointSizeF(), 11.0));

    editor.setZoomPercent(500);
    QCOMPARE(editor.zoomPercent(), 200);
    QVERIFY(qFuzzyCompare(editor.font().pointSizeF(), 22.0));

    // Redundant clamped call emits no extra signal.
    const qsizetype countAtMax = zoomSpy.count();
    editor.zoomInStep();
    QCOMPARE(editor.zoomPercent(), 200);
    QCOMPARE(zoomSpy.count(), countAtMax);

    editor.setZoomPercent(10);
    QCOMPARE(editor.zoomPercent(), 50);
    QVERIFY(qFuzzyCompare(editor.font().pointSizeF(), 5.5));

    editor.resetZoom();
    QCOMPARE(editor.zoomPercent(), 100);
    QVERIFY(qFuzzyCompare(editor.font().pointSizeF(), 11.0));

    editor.setCuratedFontCategory(ste::FontCategory::Monospace);
    QCOMPARE(editor.font().families(),
             (QStringList{QStringLiteral("Noto Sans Mono"), QStringLiteral("DejaVu Sans Mono"),
                          QStringLiteral("monospace")}));
}

void TestNoteEditor::noteEditorCtrlWheelZoomAndEnterExtendsDocument() {
    TestableNoteEditor editor;
    editor.resize(480, 180);
    editor.show();
    QVERIFY(QTest::qWaitForWindowExposed(&editor));

    auto sendWheel = [&editor](int angleDeltaY, Qt::KeyboardModifiers mods) {
        const QPointF localPos(100.0, 80.0);
        const QPointF globalPos = editor.viewport()->mapToGlobal(localPos);
        QWheelEvent ev(localPos, globalPos, QPoint(0, 0), QPoint(0, angleDeltaY), Qt::NoButton,
                       mods, Qt::NoScrollPhase, false);
        QApplication::sendEvent(editor.viewport(), &ev);
        QApplication::processEvents();
    };

    // Wheel without Ctrl does not change zoom.
    sendWheel(120, Qt::NoModifier);
    QCOMPARE(editor.zoomPercent(), 100);

    // Ctrl+Wheel zooms in 5% market-standard steps per 120-unit notch.
    sendWheel(120, Qt::ControlModifier);
    QCOMPARE(editor.zoomPercent(), 105);

    // Sub-notch deltas accumulate cleanly (60 + 60 = 120 -> +5%).
    sendWheel(60, Qt::ControlModifier);
    QCOMPARE(editor.zoomPercent(), 105);
    sendWheel(60, Qt::ControlModifier);
    QCOMPARE(editor.zoomPercent(), 110);

    // Ctrl+Wheel down zooms out 5%.
    sendWheel(-120, Qt::ControlModifier);
    QCOMPARE(editor.zoomPercent(), 105);

    // Reset zoom and fill beyond viewport height, then press Enter at the very end.
    editor.resetZoom();
    QStringList lines;
    for (int i = 0; i < 20; ++i) {
        lines.append(QStringLiteral("Line %1").arg(i));
    }
    editor.setPlainText(lines.join(QLatin1Char('\n')));
    editor.moveCursor(QTextCursor::End);
    editor.ensureCursorVisible();
    QApplication::processEvents();

    const int blocksBefore = editor.document()->blockCount();
    const qreal docHeightBefore = editor.document()->size().height();
    const int scrollMaxBefore = editor.verticalScrollBar()->maximum();

    QTest::keyClick(&editor, Qt::Key_Return);
    QApplication::processEvents();

    QCOMPARE(editor.document()->blockCount(), blocksBefore + 1);
    QVERIFY2(editor.document()->size().height() > docHeightBefore,
             qPrintable(QStringLiteral("docHeight before=%1 after=%2")
                            .arg(docHeightBefore)
                            .arg(editor.document()->size().height())));
    QVERIFY2(editor.verticalScrollBar()->maximum() > scrollMaxBefore,
             qPrintable(QStringLiteral("scrollMax before=%1 after=%2")
                            .arg(scrollMaxBefore)
                            .arg(editor.verticalScrollBar()->maximum())));
    QVERIFY(editor.cursorRect().bottom() <= editor.viewport()->height() + 4);

    // Pressing Enter repeatedly on empty lines MUST continue creating new blocks,
    // growing document height, and preserving 125% line spacing.
    for (int i = 0; i < 4; ++i) {
        const int prevBlocks = editor.document()->blockCount();
        const int prevBlockNum = editor.textCursor().blockNumber();
        const qreal prevHeight = editor.document()->size().height();

        QTest::keyClick(&editor, Qt::Key_Return);
        QApplication::processEvents();

        QCOMPARE(editor.document()->blockCount(), prevBlocks + 1);
        QCOMPARE(editor.textCursor().blockNumber(), prevBlockNum + 1);
        QVERIFY(editor.document()->size().height() > prevHeight);
        QVERIFY(qFuzzyCompare(editor.textCursor().blockFormat().lineHeight(),
                              static_cast<qreal>(ste::kDefaultLineHeightPercent)));
    }
    QVERIFY(editor.verticalScrollBar()->maximum() > scrollMaxBefore);
    QVERIFY(editor.cursorRect().bottom() <= editor.viewport()->height() + 4);
}

void TestNoteEditor::noteEditorJumpToBlockAndSafePlainTextPaste() {
    TestableNoteEditor editor;
    editor.show();
    QVERIFY(QTest::qWaitForWindowExposed(&editor));

    editor.setPlainText(QStringLiteral("Block 0\nBlock 1\nBlock 2\nBlock 3"));
    editor.jumpToBlock(2);
    QCOMPARE(editor.textCursor().blockNumber(), 2);

    editor.jumpToBlock(999); // Out-of-bounds is safely ignored.
    QCOMPARE(editor.textCursor().blockNumber(), 2);

    QMimeData mime;
    mime.setHtml(QStringLiteral("<b>Bold</b> <img src=\"http://evil.invalid/x.png\">"));
    mime.setText(QStringLiteral("Safe plain text"));
    editor.insertFromMimeData(&mime);
    QVERIFY(editor.toPlainText().contains(QStringLiteral("Safe plain text")));
    QVERIFY(!editor.toHtml().contains(QStringLiteral("evil.invalid")));
}

void TestNoteEditor::undoRedoIsScopedToActiveDocumentAndExcludesSidebarTree() {
    // Separate NoteDocument instances have independent undo stacks.
    ste::NoteDocument docA;
    ste::NoteDocument docB;

    QTextCursor cursorA(&docA);
    cursorA.insertText(QStringLiteral("Alpha"));
    QTextCursor cursorB(&docB);
    cursorB.insertText(QStringLiteral("Beta"));

    docA.undo();
    QCOMPARE(docA.toPlainText(), QString());
    QCOMPARE(docB.toPlainText(), QStringLiteral("Beta"));

    // MainWindow editor undo/redo (Ctrl+Z / Ctrl+Y) excludes sidebar tree mutations.
    ste::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    ste::NodeTreeModel* tree = window.nodeTreeModel();
    ste::NoteEditor* editor = window.noteEditor();
    QVERIFY(tree != nullptr);
    QVERIFY(editor != nullptr);

    std::vector<ste::NodeMeta> initialNodes = {
        ste::NodeMeta{
            .title = QStringLiteral("Root"), .parentId = std::nullopt, .id = 1, .sortOrder = 0},
    };
    tree->resetFromMetadata(initialNodes);
    QVERIFY(!editor->document()->isUndoAvailable());

    editor->setFocus();
    QApplication::processEvents();
    QTest::keyClicks(editor, QStringLiteral("Hello"));
    QCOMPARE(editor->toPlainText(), QStringLiteral("Hello"));
    verifyAllBlocksHaveDefaultLineSpacing(*editor->document(), "afterTyping");

    // Mutate the sidebar tree after typing.
    std::vector<ste::NodeMeta> updatedNodes = {
        ste::NodeMeta{.title = QStringLiteral("Renamed Root"),
                      .parentId = std::nullopt,
                      .id = 1,
                      .sortOrder = 0},
        ste::NodeMeta{.title = QStringLiteral("Child"), .parentId = 1, .id = 2, .sortOrder = 0},
    };
    tree->resetFromMetadata(updatedNodes);

    // Ctrl+Z undoes editor text only; sidebar tree stays untouched.
    QTest::keyClick(editor, Qt::Key_Z, Qt::ControlModifier);
    QCOMPARE(editor->toPlainText(), QString());
    QCOMPARE(tree->rowCount(), 1);
    QCOMPARE(tree->titleForNodeId(1), QStringLiteral("Renamed Root"));
    QCOMPARE(tree->rowCount(tree->indexForNodeId(1)), 1);

    // Ctrl+Y redoes editor text only; sidebar tree stays untouched.
    QTest::keyClick(editor, Qt::Key_Y, Qt::ControlModifier);
    QCOMPARE(editor->toPlainText(), QStringLiteral("Hello"));
    QCOMPARE(tree->titleForNodeId(1), QStringLiteral("Renamed Root"));
    QCOMPARE(tree->rowCount(tree->indexForNodeId(1)), 1);
}

void TestNoteEditor::noteEditorClickPastEndOfLineMovesCaretToEnd() {
    ste::NoteEditor editor;
    editor.resize(640, 240);
    editor.setPlainText(QStringLiteral("Short\nSecond line here\nEnd"));
    editor.show();
    QVERIFY(QTest::qWaitForWindowExposed(&editor));
    QApplication::processEvents();

    // Place caret at the beginning of line 1 ("Short").
    QTextCursor startCursor = editor.textCursor();
    startCursor.setPosition(0);
    editor.setTextCursor(startCursor);
    QCOMPARE(editor.textCursor().position(), 0);

    // Click far to the right in the empty area of line 1 ("Short").
    const QRect firstLineRect = editor.cursorRect(startCursor);
    const QPoint emptyRightPoint(editor.viewport()->width() - 20, firstLineRect.center().y());
    QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier, emptyRightPoint);
    QApplication::processEvents();
    QCOMPARE(editor.textCursor().position(), 5); // End of "Short".

    // Shift+click far to the right of line 2 ("Second line here") selects to EOL.
    QTextCursor secondStart(editor.document()->findBlockByNumber(1));
    editor.setTextCursor(secondStart);
    const QRect secondLineRect = editor.cursorRect(secondStart);
    const QPoint emptyRightLine2(editor.viewport()->width() - 20, secondLineRect.center().y());
    QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::ShiftModifier, emptyRightLine2);
    QApplication::processEvents();
    QCOMPARE(editor.textCursor().selectedText(), QStringLiteral("Second line here"));
}

QTEST_MAIN(TestNoteEditor)
#include "test_note_editor.moc"
