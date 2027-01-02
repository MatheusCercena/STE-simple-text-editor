#include "ui/NoteEditor.h"
#include "utils/HtmlSanitizer.h"

#include <QBuffer>
#include <QImage>
#include <QMimeData>
#include <QSignalSpy>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextDocumentFragment>
#include <QtTest>

namespace {

// Thin subclass exposing protected insertFromMimeData() for direct unit testing.
class TestableNoteEditor : public ste::NoteEditor {
public:
    using ste::NoteEditor::insertFromMimeData;
    using ste::NoteEditor::NoteEditor;
};

} // namespace

class TestHtmlSanitizer : public QObject {
    Q_OBJECT

private slots:
    void stripsScriptsStylesEmbedsCommentsAndEventHandlers();
    void filtersExternalImageSourcesAndAllowsInternalDbImages();
    void stripsDarkModeBreakingAndExternalCssWhileKeepingSafeStyles();
    void preservesSupportedFormattingTagsAndUnwrapsUnsupportedTags();
    void handlesMalformedMarkupAndUnclosedTagsSafely();
    void noteEditorPastesPlainTextByDefaultEvenWithHtmlMime();
    void noteEditorRichPastePromptAcceptsSanitizedHtmlOrFallsBackToPlainText();
    void noteEditorRichPasteModeImportsOfflineDataImagesAndBlocksRemoteUrls();
    void noteEditorRichPasteNormalizesParagraphMarginsAndHeadings();
    void noteEditorFirstPasteNoticeFiresOnce();
};

void TestHtmlSanitizer::stripsScriptsStylesEmbedsCommentsAndEventHandlers() {
    const QString input =
        QStringLiteral("<!DOCTYPE html>"
                       "<html><head><title>Evil</title><style>body { background: white; }</style>"
                       "<link rel=\"stylesheet\" href=\"https://evil.invalid/x.css\"></head>"
                       "<body><!-- secret comment -->"
                       "<script>if (1 < 2) { alert('xss'); }</script>"
                       "<iframe src=\"https://evil.invalid\">fallback</iframe>"
                       "<object data=\"https://evil.invalid/x.swf\">obj</object>"
                       "<embed src=\"https://evil.invalid/e.swf\">"
                       "<p onclick=\"alert(1)\" onmouseover=evil()>Clean <b>text</b></p>"
                       "</body></html>");

    const QString output = ste::HtmlSanitizer::sanitize(input);
    QVERIFY(!output.contains(QStringLiteral("<script"), Qt::CaseInsensitive));
    QVERIFY(!output.contains(QStringLiteral("alert("), Qt::CaseInsensitive));
    QVERIFY(!output.contains(QStringLiteral("<style"), Qt::CaseInsensitive));
    QVERIFY(!output.contains(QStringLiteral("background: white"), Qt::CaseInsensitive));
    QVERIFY(!output.contains(QStringLiteral("<iframe"), Qt::CaseInsensitive));
    QVERIFY(!output.contains(QStringLiteral("<object"), Qt::CaseInsensitive));
    QVERIFY(!output.contains(QStringLiteral("<embed"), Qt::CaseInsensitive));
    QVERIFY(!output.contains(QStringLiteral("<link"), Qt::CaseInsensitive));
    QVERIFY(!output.contains(QStringLiteral("secret comment"), Qt::CaseInsensitive));
    QVERIFY(!output.contains(QStringLiteral("onclick"), Qt::CaseInsensitive));
    QVERIFY(!output.contains(QStringLiteral("onmouseover"), Qt::CaseInsensitive));
    QCOMPARE(output, QStringLiteral("<p>Clean <b>text</b></p>"));
}

void TestHtmlSanitizer::filtersExternalImageSourcesAndAllowsInternalDbImages() {
    const QString input =
        QStringLiteral("<img src=\"http://evil.invalid/a.png\" alt=\"http\">"
                       "<img src=\"https://evil.invalid/b.png\">"
                       "<img src=\"file:///etc/passwd\">"
                       "<img src=\"ftp://evil.invalid/c.webp\">"
                       "<img src=\"data:image/png;base64,AAAA\">"
                       "<img src=\"&#104;ttps://evil.invalid/encoded.png\">"
                       "<img src=\"db://other/42\">"
                       "<img src=\"db://img/42?q=1\">"
                       "<img src=\"db://img/42#frag\">"
                       "<img src=\"db://img/notanumber\">"
                       "<img src=\"db://img/42\" alt=\"Saved\" width=\"320\" onerror=\"alert(1)\">"
                       "<img src=\"DB://IMG/pending/7\">"
                       "<img src=\"db://img/pending_8\">");

    const QString output = ste::HtmlSanitizer::sanitize(input);
    QVERIFY(!output.contains(QStringLiteral("evil.invalid")));
    QVERIFY(!output.contains(QStringLiteral("file:")));
    QVERIFY(!output.contains(QStringLiteral("data:")));
    QVERIFY(!output.contains(QStringLiteral("db://other")));
    QVERIFY(!output.contains(QStringLiteral("?q=1")));
    QVERIFY(!output.contains(QStringLiteral("#frag")));
    QVERIFY(!output.contains(QStringLiteral("onerror")));
    QCOMPARE(output, QStringLiteral("<img src=\"db://img/42\" alt=\"Saved\" width=\"320\">"
                                    "<img src=\"db://img/pending/7\">"
                                    "<img src=\"db://img/pending_8\">"));
}

void TestHtmlSanitizer::stripsDarkModeBreakingAndExternalCssWhileKeepingSafeStyles() {
    const QString input = QStringLiteral(
        "<p style=\"background-color:#ffffff; color:#000000; text-align:center; "
        "margin-left:24px; font-family:Comic Sans MS; line-height:300%\">One</p>"
        "<p style=\"background-image:url(https://evil.invalid/bg.png); "
        "color:rgb(255, 255, 255); text-indent:16px\">Two</p>"
        "<span style=\"color:rgb(20, 20, 20); font-weight:bold; font-style:italic; "
        "text-decoration:underline\">Three</span>"
        "<span style=\"color:rgba(255,255,255,0.2); padding-left:12pt\">Four</span>");

    const QString output = ste::HtmlSanitizer::sanitize(input);
    QVERIFY(!output.contains(QStringLiteral("background"), Qt::CaseInsensitive));
    QVERIFY(!output.contains(QStringLiteral("#000000"), Qt::CaseInsensitive));
    QVERIFY(!output.contains(QStringLiteral("Comic Sans"), Qt::CaseInsensitive));
    QVERIFY(!output.contains(QStringLiteral("line-height"), Qt::CaseInsensitive));
    QVERIFY(!output.contains(QStringLiteral("url("), Qt::CaseInsensitive));
    QVERIFY(!output.contains(QStringLiteral("evil.invalid"), Qt::CaseInsensitive));
    QVERIFY(!output.contains(QStringLiteral("rgba("), Qt::CaseInsensitive));
    QCOMPARE(output, QStringLiteral("<p style=\"text-align:center; margin-left:24px\">One</p>"
                                    "<p style=\"color:#ffffff; text-indent:16px\">Two</p>"
                                    "<span style=\"font-weight:bold; font-style:italic; "
                                    "text-decoration:underline\">Three</span>"
                                    "<span style=\"padding-left:12pt\">Four</span>"));
}

void TestHtmlSanitizer::preservesSupportedFormattingTagsAndUnwrapsUnsupportedTags() {
    const QString input =
        QStringLiteral("<h1>Title</h1>"
                       "<p align=\"right\">Hello <a href=\"https://evil.invalid\">link</a></p>"
                       "<ul><li><i>Item</i> <u>one</u></li></ul>"
                       "<ol><li><strong>Two</strong><br/>Next</li></ol>"
                       "<section><font color=\"red\">Plain</font></section>");

    const QString output = ste::HtmlSanitizer::sanitize(input);
    QVERIFY(!output.contains(QStringLiteral("<a "), Qt::CaseInsensitive));
    QVERIFY(!output.contains(QStringLiteral("href"), Qt::CaseInsensitive));
    QVERIFY(!output.contains(QStringLiteral("<section"), Qt::CaseInsensitive));
    QVERIFY(!output.contains(QStringLiteral("<font"), Qt::CaseInsensitive));
    QCOMPARE(output, QStringLiteral("<h1>Title</h1>"
                                    "<p align=\"right\">Hello link</p>"
                                    "<ul><li><i>Item</i> <u>one</u></li></ul>"
                                    "<ol><li><strong>Two</strong><br>Next</li></ol>"
                                    "Plain"));
}

void TestHtmlSanitizer::handlesMalformedMarkupAndUnclosedTagsSafely() {
    QCOMPARE(ste::HtmlSanitizer::sanitize(QStringLiteral("<b><i>text</b></i>")),
             QStringLiteral("<b><i>text</i></b>"));
    QCOMPARE(ste::HtmlSanitizer::sanitize(QStringLiteral("<b>unclosed")),
             QStringLiteral("<b>unclosed</b>"));
    QCOMPARE(ste::HtmlSanitizer::sanitize(QStringLiteral("2 < 5 & 7 > 3")),
             QStringLiteral("2 &lt; 5 & 7 > 3"));
    QCOMPARE(ste::HtmlSanitizer::sanitize(QStringLiteral("<script>unclosed()")), QString());
}

void TestHtmlSanitizer::noteEditorPastesPlainTextByDefaultEvenWithHtmlMime() {
    TestableNoteEditor editor;
    QVERIFY(!editor.promptForRichPasteEnabled());

    int callbackCalls = 0;
    editor.setRichPasteConfirmCallback([&callbackCalls]() {
        ++callbackCalls;
        return true;
    });

    QMimeData mime;
    mime.setHtml(QStringLiteral("<b>Bold</b> <script>alert(1)</script> "
                                "<img src=\"https://evil.invalid/x.png\">"));
    mime.setText(QStringLiteral("Plain fallback"));

    editor.insertFromMimeData(&mime);
    QCOMPARE(callbackCalls, 0);
    QCOMPARE(editor.toPlainText(), QStringLiteral("Plain fallback"));
    QVERIFY(!editor.toHtml().contains(QStringLiteral("font-weight:700")));
    QVERIFY(!editor.toHtml().contains(QStringLiteral("evil.invalid")));
}

void TestHtmlSanitizer::noteEditorRichPastePromptAcceptsSanitizedHtmlOrFallsBackToPlainText() {
    TestableNoteEditor editor;
    editor.setPromptForRichPasteEnabled(true);
    QVERIFY(editor.promptForRichPasteEnabled());

    QMimeData mime;
    mime.setHtml(QStringLiteral("<p style=\"background-color:#ffffff; color:#000000\">"
                                "<b>Bold</b> word</p>"
                                "<script>alert(1)</script>"
                                "<img src=\"https://evil.invalid/track.png\">"));
    mime.setText(QStringLiteral("Plain declined"));

    // Without a callback configured, paste safely falls back to plain text.
    editor.insertFromMimeData(&mime);
    QCOMPARE(editor.toPlainText(), QStringLiteral("Plain declined"));

    // When callback declines, paste falls back to plain text.
    editor.clear();
    int calls = 0;
    editor.setRichPasteConfirmCallback([&calls]() {
        ++calls;
        return false;
    });
    editor.insertFromMimeData(&mime);
    QCOMPARE(calls, 1);
    QCOMPARE(editor.toPlainText(), QStringLiteral("Plain declined"));

    // When callback accepts, sanitized HTML formatting is inserted with dangerous content stripped.
    editor.clear();
    editor.setRichPasteConfirmCallback([&calls]() {
        ++calls;
        return true;
    });
    editor.insertFromMimeData(&mime);
    QCOMPARE(calls, 2);
    QCOMPARE(editor.toPlainText(), QStringLiteral("Bold word"));
    QVERIFY(!editor.toHtml().contains(QStringLiteral("script"), Qt::CaseInsensitive));
    QVERIFY(!editor.toHtml().contains(QStringLiteral("evil.invalid"), Qt::CaseInsensitive));
    QVERIFY(
        !editor.toHtml().contains(QStringLiteral("background-color:#ffffff"), Qt::CaseInsensitive));

    // Verify bold character formatting survived sanitization and insertion.
    QTextCursor cursor = editor.textCursor();
    cursor.setPosition(1); // Inside "Bold".
    QVERIFY(cursor.charFormat().fontWeight() >= QFont::Bold);
}

void TestHtmlSanitizer::noteEditorRichPasteModeImportsOfflineDataImagesAndBlocksRemoteUrls() {
    QImage sample(8, 8, QImage::Format_ARGB32);
    sample.fill(Qt::red);
    QByteArray pngBytes;
    QBuffer buffer(&pngBytes);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(sample.save(&buffer, "PNG"));
    const QString dataUri =
        QStringLiteral("data:image/png;base64,") + QString::fromLatin1(pngBytes.toBase64());

    TestableNoteEditor editor;
    editor.setPasteMode(ste::PasteMode::RichText);
    QCOMPARE(editor.pasteMode(), ste::PasteMode::RichText);
    QSignalSpy imgSpy(&editor, &ste::NoteEditor::imageInsertRequested);

    QMimeData mime;
    mime.setHtml(QStringLiteral("<p><b>Hi</b> <img src=\"%1\"> "
                                "<img src=\"https://evil.invalid/tracker.png\"></p>")
                     .arg(dataUri));
    mime.setText(QStringLiteral("Hi plain"));

    editor.insertFromMimeData(&mime);
    QCOMPARE(imgSpy.count(), 1);
    QVERIFY(editor.toPlainText().contains(QStringLiteral("Hi")));
    QVERIFY(!editor.toHtml().contains(QStringLiteral("evil.invalid"), Qt::CaseInsensitive));
    QTextCursor boldCursor = editor.textCursor();
    boldCursor.setPosition(1);
    QVERIFY(boldCursor.charFormat().fontWeight() >= QFont::Bold);
}

void TestHtmlSanitizer::noteEditorRichPasteNormalizesParagraphMarginsAndHeadings() {
    TestableNoteEditor editor;
    editor.setPasteMode(ste::PasteMode::RichText);
    editor.setZoomPercent(120);

    QMimeData mime;
    mime.setHtml(QStringLiteral(
        "<p style=\"margin-top:24px; margin-bottom:36px; line-height:200%\">First paragraph</p>"
        "<p>Second paragraph</p>"
        "<div>Div line</div>"
        "<h2>Heading Two</h2>"
        "<ul><li>Item one</li><li>Item two</li></ul>"));
    mime.setText(QStringLiteral("fallback"));

    editor.insertFromMimeData(&mime);

    QCOMPARE(editor.document()->blockCount(), 6);
    for (QTextBlock block = editor.document()->begin(); block.isValid(); block = block.next()) {
        const QTextBlockFormat fmt = block.blockFormat();
        QVERIFY2(qFuzzyIsNull(fmt.topMargin()), qPrintable(QStringLiteral("Block %1 topMargin=%2")
                                                               .arg(block.blockNumber())
                                                               .arg(fmt.topMargin())));
        QVERIFY2(qFuzzyIsNull(fmt.bottomMargin()),
                 qPrintable(QStringLiteral("Block %1 bottomMargin=%2")
                                .arg(block.blockNumber())
                                .arg(fmt.bottomMargin())));
        QCOMPARE(fmt.lineHeightType(), QTextBlockFormat::ProportionalHeight);
        QVERIFY(qFuzzyCompare(fmt.lineHeight(), 125.0));
    }

    // H2 should be normalized to editor's 16pt base size scaled by 120% zoom (19.2pt).
    const QTextBlock h2Block = editor.document()->findBlockByNumber(3);
    QCOMPARE(h2Block.blockFormat().headingLevel(), 2);
    QTextCursor h2Cursor(h2Block);
    h2Cursor.movePosition(QTextCursor::Right);
    QVERIFY(qFuzzyCompare(h2Cursor.charFormat().fontPointSize(), 16.0 * 1.2));
    QVERIFY(h2Cursor.charFormat().fontWeight() >= QFont::Bold);

    // Pressing Enter after a pasted paragraph inherits zero margins.
    const int undoAfterPaste = editor.document()->availableUndoSteps();
    editor.moveCursor(QTextCursor::End);
    QTest::keyClick(&editor, Qt::Key_Return);
    const QTextBlock afterEnter = editor.textCursor().block();
    QVERIFY(qFuzzyIsNull(afterEnter.blockFormat().topMargin()));
    QVERIFY(qFuzzyIsNull(afterEnter.blockFormat().bottomMargin()));

    // Undo Enter (in Qt 6, Return inside a list item pushes 2 internal commands), then verify
    // a single Undo removes the entire pasted rich HTML atomically.
    while (editor.document()->availableUndoSteps() > undoAfterPaste) {
        editor.undo();
    }
    editor.undo();
    QVERIFY2(editor.toPlainText().isEmpty(),
             qPrintable(QStringLiteral("remaining='%1' undoSteps=%2")
                            .arg(editor.toPlainText())
                            .arg(editor.document()->availableUndoSteps())));
    QVERIFY(!editor.document()->isUndoAvailable());
}

void TestHtmlSanitizer::noteEditorFirstPasteNoticeFiresOnce() {
    TestableNoteEditor editor;
    int noticeCount = 0;
    editor.setFirstPasteNoticeCallback([&noticeCount]() { ++noticeCount; });

    // Image-only HTML wrapper (e.g., browser "Copy image") must NOT trigger the rich-text notice.
    QMimeData imageWrapperMime;
    imageWrapperMime.setHtml(QStringLiteral("<meta charset='utf-8'><img src=\"db://img/1\">"));
    editor.insertFromMimeData(&imageWrapperMime);
    QCOMPARE(noticeCount, 0);

    // First external rich text paste triggers notice once.
    QMimeData richMime;
    richMime.setHtml(QStringLiteral("<p><b>Formatted</b></p>"));
    richMime.setText(QStringLiteral("Formatted"));

    editor.insertFromMimeData(&richMime);
    QCOMPARE(noticeCount, 1);
    QVERIFY(editor.pasteNoticeShown());
    QCOMPARE(editor.toPlainText(), QStringLiteral("Formatted"));
    {
        QTextCursor c = editor.textCursor();
        c.setPosition(1);
        QVERIFY(c.charFormat().fontWeight() < QFont::Bold); // Default PlainText mode.
    }

    // Subsequent pastes never fire the notice again.
    editor.clear();
    editor.setPasteMode(ste::PasteMode::RichText);
    editor.insertFromMimeData(&richMime);
    QCOMPARE(noticeCount, 1);
    {
        QTextCursor c = editor.textCursor();
        c.setPosition(1);
        QVERIFY(c.charFormat().fontWeight() >= QFont::Bold); // RichText mode.
    }
}

QTEST_MAIN(TestHtmlSanitizer)
#include "test_html_sanitizer.moc"
