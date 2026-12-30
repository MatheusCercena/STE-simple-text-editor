#include "ui/ImageCropDialog.h"
#include "ui/ImageZoomDialog.h"
#include "ui/NoteDocument.h"
#include "ui/NoteEditor.h"

#include <QColor>
#include <QCoreApplication>
#include <QImage>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPointF>
#include <QRect>
#include <QScrollArea>
#include <QSignalSpy>
#include <QTest>
#include <QTextBlock>
#include <QTextFragment>
#include <QTextImageFormat>

#include <cmath>

namespace {

QImage makeQuadrantImage(int width, int height) {
    QImage img(width, height, QImage::Format_ARGB32);
    img.fill(Qt::black);
    QPainter p(&img);
    p.fillRect(0, 0, width / 2, height / 2, QColor(220, 40, 40));
    p.fillRect(width / 2, 0, width - (width / 2), height / 2, QColor(40, 200, 40));
    p.fillRect(0, height / 2, width / 2, height - (height / 2), QColor(40, 80, 220));
    p.fillRect(width / 2, height / 2, width - (width / 2), height - (height / 2),
               QColor(230, 200, 40));
    return img;
}

QTextImageFormat imageFormatAt(const ste::NoteDocument* doc, int pos) {
    if (doc == nullptr) {
        return {};
    }
    const QTextBlock block = doc->findBlock(pos);
    for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment frag = it.fragment();
        if (frag.isValid() && pos >= frag.position() && pos < frag.position() + frag.length() &&
            frag.charFormat().isImageFormat()) {
            return frag.charFormat().toImageFormat();
        }
    }
    return {};
}

} // namespace

class TestImageDialogs : public QObject {
    Q_OBJECT

private slots:
    void cropDialogDefaultsPresetsAndReset() {
        const QImage src = makeQuadrantImage(320, 200);
        ste::ImageCropDialog dialog(src);

        QCOMPARE(dialog.cropRect(), QRect(0, 0, 320, 200));
        QCOMPARE(dialog.croppedImage().size(), QSize(320, 200));

        // 1:1 square preset must constrain width == height within source bounds.
        dialog.setAspectPreset(ste::CropAspectPreset::Square1x1);
        const QRect squareRect = dialog.cropRect();
        QCOMPARE(squareRect.width(), squareRect.height());
        QCOMPARE(squareRect.width(), 200);
        QVERIFY(src.rect().contains(squareRect));

        // 16:9 wide preset must maintain 16:9 aspect ratio within rounding tolerance.
        dialog.setAspectPreset(ste::CropAspectPreset::Wide16x9);
        const QRect wideRect = dialog.cropRect();
        QVERIFY(src.rect().contains(wideRect));
        const double actualRatio =
            static_cast<double>(wideRect.width()) / static_cast<double>(wideRect.height());
        QVERIFY2(std::abs(actualRatio - (16.0 / 9.0)) < 0.05, "16:9 aspect ratio mismatch");

        // Free mode explicit crop + pixel verification.
        dialog.setAspectPreset(ste::CropAspectPreset::Free);
        dialog.setCropRect(QRect(180, 110, 100, 70));
        QCOMPARE(dialog.cropRect(), QRect(180, 110, 100, 70));
        const QImage cropped = dialog.croppedImage();
        QCOMPARE(cropped.size(), QSize(100, 70));
        QCOMPARE(cropped.pixelColor(10, 10), src.pixelColor(190, 120));

        // Minimum size clamping (16x16).
        dialog.setCropRect(QRect(10, 10, 4, 4));
        QCOMPARE(dialog.cropRect().width(), ste::ImageCropDialog::kMinCropSizePx);
        QCOMPARE(dialog.cropRect().height(), ste::ImageCropDialog::kMinCropSizePx);

        // Reset restores full image and Free preset.
        dialog.resetCrop();
        QCOMPARE(dialog.aspectPreset(), ste::CropAspectPreset::Free);
        QCOMPARE(dialog.cropRect(), QRect(0, 0, 320, 200));
    }

    void cropDialogMouseMoveDrag() {
        const QImage src = makeQuadrantImage(200, 200);
        ste::ImageCropDialog dialog(src);
        dialog.resize(600, 500);
        dialog.show();
        QCoreApplication::processEvents();

        dialog.setCropRect(QRect(20, 20, 100, 100));
        QWidget* canvas = dialog.canvasWidget();
        QVERIFY(canvas != nullptr);

        // Drag from inside the crop rect (roughly top-left quadrant of canvas) to the right/down.
        const QPointF startPos(canvas->width() * 0.40, canvas->height() * 0.40);
        const QPointF endPos(startPos.x() + 40.0, startPos.y() + 30.0);

        QMouseEvent press(QEvent::MouseButtonPress, startPos, startPos, Qt::LeftButton,
                          Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(canvas, &press);

        QMouseEvent move(QEvent::MouseMove, endPos, endPos, Qt::NoButton, Qt::LeftButton,
                         Qt::NoModifier);
        QCoreApplication::sendEvent(canvas, &move);

        QMouseEvent release(QEvent::MouseButtonRelease, endPos, endPos, Qt::LeftButton,
                            Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(canvas, &release);

        const QRect moved = dialog.cropRect();
        QCOMPARE(moved.size(), QSize(100, 100));
        QVERIFY(moved.left() > 20);
        QVERIFY(moved.top() > 20);
    }

    void zoomDialogTransitionsAndClamping() {
        const QImage smallImg = makeQuadrantImage(400, 300);
        ste::ImageZoomDialog dialog(smallImg);
        QVERIFY(dialog.scrollArea() != nullptr);
        QVERIFY(dialog.zoomStatusLabel() != nullptr);

        // Small image fits inside default window -> starts at 100%.
        QCOMPARE(dialog.zoomPercent(), 100);
        QVERIFY(!dialog.isFitToWindow());
        QCOMPARE(dialog.zoomStatusLabel()->text(), QStringLiteral("100%"));

        dialog.zoomIn();
        QCOMPARE(dialog.zoomPercent(), 125);
        QCOMPARE(dialog.zoomStatusLabel()->text(), QStringLiteral("125%"));

        dialog.zoomOut();
        QCOMPARE(dialog.zoomPercent(), 100);
        dialog.zoomOut();
        QCOMPARE(dialog.zoomPercent(), 80);

        dialog.zoomActualSize();
        QCOMPARE(dialog.zoomPercent(), 100);
        QVERIFY(!dialog.isFitToWindow());

        dialog.fitToWindow();
        QVERIFY(dialog.isFitToWindow());
        QVERIFY(dialog.zoomFactor() >= ste::ImageZoomDialog::kMinZoomFactor);
        QVERIFY(dialog.zoomFactor() <= ste::ImageZoomDialog::kMaxZoomFactor);

        // Clamping upper and lower bounds.
        dialog.setZoomFactor(50.0);
        QVERIFY(!dialog.isFitToWindow());
        QCOMPARE(dialog.zoomFactor(), ste::ImageZoomDialog::kMaxZoomFactor);
        QCOMPARE(dialog.zoomPercent(), 800);

        dialog.setZoomFactor(0.001);
        QCOMPARE(dialog.zoomFactor(), ste::ImageZoomDialog::kMinZoomFactor);
        QCOMPARE(dialog.zoomPercent(), 10);

        // Large image opens in fit-to-window mode below 100%.
        const QImage largeImg = makeQuadrantImage(2400, 1600);
        ste::ImageZoomDialog largeDialog(largeImg);
        QVERIFY(largeDialog.isFitToWindow());
        QVERIFY(largeDialog.zoomFactor() < 1.0);
    }

    void noteEditorReplaceInlineImageAndUndo() {
        ste::NoteEditor editor;
        ste::NoteDocument doc;
        editor.setActiveNoteDocument(&doc);

        const QImage original = makeQuadrantImage(120, 80);
        const int token1 = editor.insertInlineImage(original);
        QVERIFY(token1 > 0);
        QVERIFY(editor.resolvePendingImage(token1, 42, 120, 80));

        const QTextImageFormat beforeFmt = imageFormatAt(&doc, 0);
        QCOMPARE(beforeFmt.name(), QStringLiteral("db://img/42"));
        QCOMPARE(beforeFmt.width(), 120.0);
        QCOMPARE(beforeFmt.height(), 80.0);

        QSignalSpy insertSpy(&editor, &ste::NoteEditor::imageInsertRequested);
        const QImage cropped = makeQuadrantImage(60, 40);
        const int token2 = editor.replaceInlineImage(0, cropped);
        QVERIFY(token2 > 0);
        QVERIFY(token2 != token1);
        QCOMPARE(insertSpy.count(), 1);
        QCOMPARE(insertSpy.at(0).at(0).toInt(), token2);
        QCOMPARE(insertSpy.at(0).at(1).value<QImage>().size(), QSize(60, 40));

        const QTextImageFormat pendingFmt = imageFormatAt(&doc, 0);
        QCOMPARE(pendingFmt.name(), QStringLiteral("db://img/pending_%1").arg(token2));
        QCOMPARE(pendingFmt.width(), 60.0);
        QCOMPARE(pendingFmt.height(), 40.0);

        QVERIFY(editor.resolvePendingImage(token2, 99, 60, 40));
        const QTextImageFormat resolvedFmt = imageFormatAt(&doc, 0);
        QCOMPARE(resolvedFmt.name(), QStringLiteral("db://img/99"));
        QCOMPARE(resolvedFmt.width(), 60.0);
        QCOMPARE(resolvedFmt.height(), 40.0);

        // Single-step Undo must restore the original image format.
        editor.undo();
        const QTextImageFormat undoneFmt = imageFormatAt(&doc, 0);
        QCOMPARE(undoneFmt.name(), QStringLiteral("db://img/42"));
        QCOMPARE(undoneFmt.width(), 120.0);
        QCOMPARE(undoneFmt.height(), 80.0);
    }
};

QTEST_MAIN(TestImageDialogs)
#include "test_image_dialogs.moc"
