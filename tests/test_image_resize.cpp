#include "ui/NoteDocument.h"
#include "ui/NoteEditor.h"

#include <QAction>
#include <QApplication>
#include <QColor>
#include <QImage>
#include <QMenu>
#include <QMouseEvent>
#include <QPoint>
#include <QPointF>
#include <QRectF>
#include <QSignalSpy>
#include <QTextBlock>
#include <QTextFragment>
#include <QTextImageFormat>
#include <QtTest>

#include <memory>
#include <optional>

namespace {

QImage makeSolidImage(int width, int height, const QColor& color) {
    QImage image(width, height, QImage::Format_ARGB32);
    image.fill(color);
    return image;
}

std::optional<QTextImageFormat> findFirstImageFormat(const ste::NoteDocument* doc,
                                                     int* docPosOut = nullptr) {
    if (doc == nullptr) {
        return std::nullopt;
    }
    for (QTextBlock block = doc->begin(); block.isValid(); block = block.next()) {
        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (fragment.isValid() && fragment.charFormat().isImageFormat()) {
                if (docPosOut != nullptr) {
                    *docPosOut = fragment.position();
                }
                return fragment.charFormat().toImageFormat();
            }
        }
    }
    return std::nullopt;
}

QAction* findActionByText(const QMenu* menu, const QString& text) {
    if (menu == nullptr) {
        return nullptr;
    }
    for (QAction* action : menu->actions()) {
        if (action != nullptr && action->text() == text) {
            return action;
        }
    }
    return nullptr;
}

void sendViewportMouseMove(QWidget* viewport, const QPointF& pos, Qt::MouseButtons buttons) {
    QMouseEvent moveEvent(QEvent::MouseMove, pos, viewport->mapToGlobal(pos), Qt::NoButton, buttons,
                          Qt::NoModifier);
    QApplication::sendEvent(viewport, &moveEvent);
}

} // namespace

class TestImageResize : public QObject {
    Q_OBJECT

private slots:
    void clickSelectsInlineImageAndClickOutsideClears();
    void dragCornerHandleResizesPreservingAspectRatioAndUndoReverts();
    void dragHandleClampsToMinimumSizePreservingAspectRatio();
    void contextMenuAndDoubleClickEmitEditAndZoomHooks();
};

void TestImageResize::clickSelectsInlineImageAndClickOutsideClears() {
    ste::NoteEditor editor;
    editor.resize(640, 480);
    editor.show();
    QVERIFY(QTest::qWaitForWindowExposed(&editor));

    const int token = editor.insertInlineImage(makeSolidImage(200, 100, Qt::red));
    QVERIFY(token > 0);
    QVERIFY(editor.resolvePendingImage(token, ste::ImageId{42}, 200, 100));

    editor.append(QStringLiteral("Plain text paragraph below image."));
    QCoreApplication::processEvents();

    QVERIFY(!editor.hasSelectedImage());

    // Click inside the inline image near the top-left of the document.
    const QPoint clickInside(60, 50);
    QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier, clickInside);
    QCoreApplication::processEvents();

    QVERIFY(editor.hasSelectedImage());
    QCOMPARE(editor.selectedImagePosition(), 0);
    const QRectF imgRect = editor.selectedImageViewportRect();
    QVERIFY(imgRect.isValid());
    QCOMPARE(qRound(imgRect.width()), 200);
    QCOMPARE(qRound(imgRect.height()), 100);

    // Exercise paintEvent() with selection border and corner handles.
    editor.viewport()->repaint();

    // Clicking outside the image clears the selection.
    const QPoint clickOutside(400, 300);
    QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier, clickOutside);
    QCoreApplication::processEvents();
    QVERIFY(!editor.hasSelectedImage());

    // Re-select and verify switching documents clears image selection.
    QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier,
                      imgRect.center().toPoint());
    QCoreApplication::processEvents();
    QVERIFY(editor.hasSelectedImage());

    ste::NoteDocument otherDoc;
    editor.setActiveNoteDocument(&otherDoc);
    QVERIFY(!editor.hasSelectedImage());
}

void TestImageResize::dragCornerHandleResizesPreservingAspectRatioAndUndoReverts() {
    ste::NoteEditor editor;
    editor.resize(640, 480);
    editor.show();
    QVERIFY(QTest::qWaitForWindowExposed(&editor));

    const int token = editor.insertInlineImage(makeSolidImage(200, 100, Qt::blue));
    QVERIFY(token > 0);
    QVERIFY(editor.resolvePendingImage(token, ste::ImageId{7}, 200, 100));
    QCoreApplication::processEvents();

    // Select the image.
    QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(60, 50));
    QCoreApplication::processEvents();
    QVERIFY(editor.hasSelectedImage());

    const QRectF imgRect = editor.selectedImageViewportRect();
    QVERIFY(imgRect.isValid());
    const QPointF bottomRight = imgRect.bottomRight();

    // Hovering over the bottom-right handle updates the cursor to Qt::SizeFDiagCursor.
    sendViewportMouseMove(editor.viewport(), bottomRight, Qt::NoButton);
    QCOMPARE(editor.viewport()->cursor().shape(), Qt::SizeFDiagCursor);

    QSignalSpy dirtySpy(&editor, &ste::NoteEditor::activeDocumentContentsChanged);

    // Drag the bottom-right handle by (+100, +50) -> 300x150 (2:1 aspect ratio preserved).
    const QPoint pressPt = bottomRight.toPoint();
    const QPoint dragTarget = pressPt + QPoint(100, 50);

    QTest::mousePress(editor.viewport(), Qt::LeftButton, Qt::NoModifier, pressPt);
    sendViewportMouseMove(editor.viewport(), QPointF(dragTarget), Qt::LeftButton);
    editor.viewport()->repaint(); // Exercise live preview overlay & dimensions badge.
    QTest::mouseRelease(editor.viewport(), Qt::LeftButton, Qt::NoModifier, dragTarget);
    QCoreApplication::processEvents();

    QVERIFY(dirtySpy.count() >= 1);

    std::optional<QTextImageFormat> resizedFmt = findFirstImageFormat(editor.noteDocument());
    QVERIFY(resizedFmt.has_value());
    QCOMPARE(qRound(resizedFmt->width()), 300);
    QCOMPARE(qRound(resizedFmt->height()), 150);

    // Single Ctrl+Z Undo step restores the previous dimensions.
    editor.undo();
    QCoreApplication::processEvents();

    std::optional<QTextImageFormat> undoneFmt = findFirstImageFormat(editor.noteDocument());
    QVERIFY(undoneFmt.has_value());
    QCOMPARE(qRound(undoneFmt->width()), 200);
    QCOMPARE(qRound(undoneFmt->height()), 100);

    // Redo re-applies the resized dimensions.
    editor.redo();
    QCoreApplication::processEvents();

    std::optional<QTextImageFormat> redoneFmt = findFirstImageFormat(editor.noteDocument());
    QVERIFY(redoneFmt.has_value());
    QCOMPARE(qRound(redoneFmt->width()), 300);
    QCOMPARE(qRound(redoneFmt->height()), 150);
}

void TestImageResize::dragHandleClampsToMinimumSizePreservingAspectRatio() {
    ste::NoteEditor editor;
    editor.resize(640, 480);
    editor.show();
    QVERIFY(QTest::qWaitForWindowExposed(&editor));

    const int token = editor.insertInlineImage(makeSolidImage(200, 100, Qt::green));
    QVERIFY(token > 0);
    QVERIFY(editor.resolvePendingImage(token, ste::ImageId{11}, 200, 100));
    QCoreApplication::processEvents();

    QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(60, 50));
    QCoreApplication::processEvents();
    QVERIFY(editor.hasSelectedImage());

    const QRectF imgRect = editor.selectedImageViewportRect();
    const QPoint pressPt = imgRect.bottomRight().toPoint();
    const QPoint tinyTarget = imgRect.topLeft().toPoint() + QPoint(4, 4);

    QTest::mousePress(editor.viewport(), Qt::LeftButton, Qt::NoModifier, pressPt);
    sendViewportMouseMove(editor.viewport(), QPointF(tinyTarget), Qt::LeftButton);
    QTest::mouseRelease(editor.viewport(), Qt::LeftButton, Qt::NoModifier, tinyTarget);
    QCoreApplication::processEvents();

    std::optional<QTextImageFormat> clampedFmt = findFirstImageFormat(editor.noteDocument());
    QVERIFY(clampedFmt.has_value());
    QVERIFY(clampedFmt->width() >= 32.0);
    QVERIFY(clampedFmt->height() >= 32.0);
    // For a 2:1 image with 32px minimum dimension, height clamps to 32 and width to 64.
    QCOMPARE(qRound(clampedFmt->height()), 32);
    QCOMPARE(qRound(clampedFmt->width()), 64);
}

void TestImageResize::contextMenuAndDoubleClickEmitEditAndZoomHooks() {
    ste::NoteEditor editor;
    editor.resize(640, 480);
    editor.show();
    QVERIFY(QTest::qWaitForWindowExposed(&editor));

    const int token = editor.insertInlineImage(makeSolidImage(160, 120, Qt::cyan));
    QVERIFY(token > 0);
    QVERIFY(editor.resolvePendingImage(token, ste::ImageId{99}, 160, 120));
    QCoreApplication::processEvents();

    int expectedDocPos = -1;
    QVERIFY(findFirstImageFormat(editor.noteDocument(), &expectedDocPos).has_value());
    QVERIFY(expectedDocPos >= 0);

    // Select once to get exact viewport center of the image.
    QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(60, 50));
    QCoreApplication::processEvents();
    const QRectF imgRect = editor.selectedImageViewportRect();
    QVERIFY(imgRect.isValid());
    const QPoint imgCenter = imgRect.center().toPoint();

    QSignalSpy editSpy(&editor, &ste::NoteEditor::imageEditRequested);
    QSignalSpy zoomSpy(&editor, &ste::NoteEditor::imageZoomRequested);

    // Right-click context menu on the image exposes Edit/Crop and View/Zoom hooks.
    std::unique_ptr<QMenu> imageMenu = editor.createEditorContextMenu(imgCenter);
    QVERIFY(imageMenu != nullptr);

    QAction* editAction = findActionByText(imageMenu.get(), QStringLiteral("Edit / Crop Image..."));
    QAction* zoomAction = findActionByText(imageMenu.get(), QStringLiteral("View Image (Zoom)..."));
    QVERIFY(editAction != nullptr);
    QVERIFY(zoomAction != nullptr);
    QVERIFY(editAction->isEnabled());
    QVERIFY(zoomAction->isEnabled());

    editAction->trigger();
    QCOMPARE(editSpy.count(), 1);
    QCOMPARE(editSpy.at(0).at(0).toInt(), expectedDocPos);
    QCOMPARE(editSpy.at(0).at(1).value<ste::ImageId>(), ste::ImageId{99});

    zoomAction->trigger();
    QCOMPARE(zoomSpy.count(), 1);
    QCOMPARE(zoomSpy.at(0).at(0).toInt(), expectedDocPos);
    QCOMPARE(zoomSpy.at(0).at(1).value<ste::ImageId>(), ste::ImageId{99});

    // Double-clicking the inline image emits imageZoomRequested.
    QTest::mouseDClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier, imgCenter);
    QCoreApplication::processEvents();
    QCOMPARE(zoomSpy.count(), 2);
    QCOMPARE(zoomSpy.at(1).at(0).toInt(), expectedDocPos);
    QCOMPARE(zoomSpy.at(1).at(1).value<ste::ImageId>(), ste::ImageId{99});

    // Context menu outside the image does not include image-specific actions.
    std::unique_ptr<QMenu> outsideMenu = editor.createEditorContextMenu(QPoint(500, 400));
    QVERIFY(outsideMenu != nullptr);
    QVERIFY(findActionByText(outsideMenu.get(), QStringLiteral("Edit / Crop Image...")) == nullptr);
    QVERIFY(findActionByText(outsideMenu.get(), QStringLiteral("View Image (Zoom)...")) == nullptr);
}

QTEST_MAIN(TestImageResize)
#include "test_image_resize.moc"
