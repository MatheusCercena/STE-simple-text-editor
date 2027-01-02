#include "models/NodeTreeModel.h"
#include "ui/MainToolbar.h"
#include "ui/MainWindow.h"
#include "ui/NoteDocument.h"
#include "ui/NoteEditor.h"
#include "utils/FontRegistry.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QColor>
#include <QColorDialog>
#include <QComboBox>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPalette>
#include <QSignalSpy>
#include <QTest>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextList>
#include <QTextListFormat>
#include <QTimer>
#include <QToolButton>

#include <memory>

using namespace ste;

class TestToolbarFormatting : public QObject {
    Q_OBJECT

private slots:
    void toolbarHasAllSixFr13GroupsAndDarkTheme();
    void fontSelectorStrictlyExposesThreeCuratedNotoCategories();
    void basicActionsCutCopyPasteUndoRedo();
    void characterStyleFormattingAndCaseToggle();
    void formattingShortcutsWorkWhenToolbarHiddenOrNarrow();
    void typographyFontSizeAndHeadingLevels();
    void paragraphAlignmentAndIndentation();
    void listDropdownSwitchingAndToggle();
    void zoomControlsAndBoundsPreserveDocumentState();
    void undoRedoScopedToDocumentNotSidebarTree();
    void colorPickersCloseOnOutsideClickAndRestoreFocus();
};

void TestToolbarFormatting::toolbarHasAllSixFr13GroupsAndDarkTheme() {
    MainWindow window;
    window.resize(1600, 720);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    MainToolbar* toolbar = window.mainToolbar();
    QVERIFY(toolbar != nullptr);

    // Pure black background (FR-04).
    QCOMPARE(toolbar->palette().color(QPalette::Window), QColor(Qt::black));
    QCOMPARE(toolbar->palette().color(QPalette::Base), QColor(Qt::black));

    // Group 1: Basic actions.
    QVERIFY(toolbar->cutButton() != nullptr);
    QVERIFY(toolbar->copyButton() != nullptr);
    QVERIFY(toolbar->pasteButton() != nullptr);
    QVERIFY(toolbar->undoButton() != nullptr);
    QVERIFY(toolbar->redoButton() != nullptr);

    // Group 2: Typography.
    QVERIFY(toolbar->fontComboBox() != nullptr);
    QVERIFY(toolbar->fontSizeComboBox() != nullptr);
    QVERIFY(toolbar->headingComboBox() != nullptr);

    // Group 3: Character style.
    QVERIFY(toolbar->boldButton() != nullptr);
    QVERIFY(toolbar->italicButton() != nullptr);
    QVERIFY(toolbar->underlineButton() != nullptr);
    QVERIFY(toolbar->textColorButton() != nullptr);
    QVERIFY(toolbar->textColorPickerButton() != nullptr);
    QVERIFY(toolbar->highlightColorButton() != nullptr);
    QVERIFY(toolbar->highlightColorPickerButton() != nullptr);
    QVERIFY(toolbar->toggleCaseButton() != nullptr);

    // Group 4: Paragraph.
    QVERIFY(toolbar->alignLeftButton() != nullptr);
    QVERIFY(toolbar->alignCenterButton() != nullptr);
    QVERIFY(toolbar->alignRightButton() != nullptr);
    QVERIFY(toolbar->alignJustifyButton() != nullptr);
    QVERIFY(toolbar->decreaseIndentButton() != nullptr);
    QVERIFY(toolbar->increaseIndentButton() != nullptr);

    // Group 5: Lists with dropdown menu (enough width to avoid menu-button overlapping icon).
    QVERIFY(toolbar->listButton() != nullptr);
    QVERIFY(toolbar->listMenu() != nullptr);
    QCOMPARE(toolbar->listButton()->popupMode(), QToolButton::MenuButtonPopup);
    QVERIFY(toolbar->listButton()->width() >= 42);
    QVERIFY(toolbar->styleSheet().contains(QStringLiteral("QToolButton#listButton::menu-button")));
    QVERIFY(toolbar->bulletListAction() != nullptr);
    QVERIFY(toolbar->arrowListAction() != nullptr);
    QVERIFY(toolbar->numberedListAction() != nullptr);
    QVERIFY(toolbar->removeListAction() != nullptr);

    // Group 6: Text zoom.
    QVERIFY(toolbar->zoomOutButton() != nullptr);
    QVERIFY(toolbar->zoomResetButton() != nullptr);
    QVERIFY(toolbar->zoomInButton() != nullptr);
    QCOMPARE(toolbar->zoomResetButton()->text(), QStringLiteral("100%"));
}

void TestToolbarFormatting::fontSelectorStrictlyExposesThreeCuratedNotoCategories() {
    MainWindow window;
    QComboBox* fontCombo = window.mainToolbar()->fontComboBox();
    QVERIFY(fontCombo != nullptr);

    const QStringList expected = FontRegistry::primaryFamilyNames();
    QCOMPARE(expected.size(), 3);
    QCOMPARE(fontCombo->count(), 3);
    for (int i = 0; i < 3; ++i) {
        QCOMPARE(fontCombo->itemText(i), expected.at(i));
    }
}

void TestToolbarFormatting::basicActionsCutCopyPasteUndoRedo() {
    MainWindow window;
    MainToolbar* toolbar = window.mainToolbar();
    NoteEditor* editor = window.noteEditor();

    QVERIFY(!toolbar->undoButton()->isEnabled());
    QVERIFY(!toolbar->redoButton()->isEnabled());
    QVERIFY(!toolbar->cutButton()->isEnabled());
    QVERIFY(!toolbar->copyButton()->isEnabled());

    editor->insertPlainText(QStringLiteral("alpha beta"));
    QVERIFY(toolbar->undoButton()->isEnabled());

    // Select all -> copy/cut enabled.
    editor->selectAll();
    QVERIFY(toolbar->copyButton()->isEnabled());
    QVERIFY(toolbar->cutButton()->isEnabled());

    toolbar->copyButton()->click();
    QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("alpha beta"));

    toolbar->cutButton()->click();
    QVERIFY(editor->toPlainText().isEmpty());

    // Undo restores cut text.
    toolbar->undoButton()->click();
    QCOMPARE(editor->toPlainText(), QStringLiteral("alpha beta"));
    QVERIFY(toolbar->redoButton()->isEnabled());

    // Redo re-applies cut.
    toolbar->redoButton()->click();
    QVERIFY(editor->toPlainText().isEmpty());

    // Paste safe plain text from clipboard (suppress modal first-paste notice in headless test).
    int firstPasteNoticeCount = 0;
    editor->setFirstPasteNoticeCallback([&firstPasteNoticeCount]() { ++firstPasteNoticeCount; });
    auto* mime = new QMimeData();
    mime->setText(QStringLiteral("pasted"));
    mime->setHtml(QStringLiteral("<b>pasted</b>"));
    QApplication::clipboard()->setMimeData(mime);
    toolbar->pasteButton()->click();
    QCOMPARE(firstPasteNoticeCount, 1);
    QCOMPARE(editor->toPlainText(), QStringLiteral("pasted"));
    QVERIFY(editor->currentCharFormat().fontWeight() < QFont::Bold);
}

void TestToolbarFormatting::characterStyleFormattingAndCaseToggle() {
    MainWindow window;
    MainToolbar* toolbar = window.mainToolbar();
    NoteEditor* editor = window.noteEditor();

    int pickerCallCount = 0;
    QColor nextColor(0x00, 0xCC, 0xFF);
    window.setColorPickerCallback([&nextColor, &pickerCallCount](const QColor&, const QString&) {
        ++pickerCallCount;
        return nextColor;
    });

    editor->insertPlainText(QStringLiteral("hello world"));
    editor->selectAll();

    // Bold, Italic, Underline toggles.
    toolbar->boldButton()->click();
    QVERIFY(editor->currentFormatState().bold);
    QVERIFY(toolbar->boldButton()->isChecked());

    toolbar->italicButton()->click();
    QVERIFY(editor->currentFormatState().italic);
    QVERIFY(toolbar->italicButton()->isChecked());

    toolbar->underlineButton()->click();
    QVERIFY(editor->currentFormatState().underline);
    QVERIFY(toolbar->underlineButton()->isChecked());

    // Clicking the main color buttons applies directly without opening the picker.
    const QColor defaultTextColor = toolbar->lastTextColor();
    toolbar->textColorButton()->click();
    QCOMPARE(pickerCallCount, 0);
    QCOMPARE(editor->currentFormatState().textColor, defaultTextColor);

    const QColor defaultHighlightColor = toolbar->lastHighlightColor();
    toolbar->highlightColorButton()->click();
    QCOMPARE(pickerCallCount, 0);
    QCOMPARE(editor->currentFormatState().highlightColor, defaultHighlightColor);

    // Arrow picker buttons open the picker callback, update the stored color, and apply it.
    toolbar->textColorPickerButton()->click();
    QCOMPARE(pickerCallCount, 1);
    QCOMPARE(toolbar->lastTextColor(), QColor(0x00, 0xCC, 0xFF));
    QCOMPARE(editor->currentFormatState().textColor, QColor(0x00, 0xCC, 0xFF));

    nextColor = QColor(0x33, 0x33, 0x00);
    toolbar->highlightColorPickerButton()->click();
    QCOMPARE(pickerCallCount, 2);
    QCOMPARE(toolbar->lastHighlightColor(), QColor(0x33, 0x33, 0x00));
    QCOMPARE(editor->currentFormatState().highlightColor, QColor(0x33, 0x33, 0x00));

    // Applying again via main buttons reuses the chosen colors with zero picker calls.
    editor->setTextColorValue(Qt::white);
    editor->setHighlightColorValue(Qt::transparent);
    toolbar->textColorButton()->click();
    toolbar->highlightColorButton()->click();
    QCOMPARE(pickerCallCount, 2);
    QCOMPARE(editor->currentFormatState().textColor, QColor(0x00, 0xCC, 0xFF));
    QCOMPARE(editor->currentFormatState().highlightColor, QColor(0x33, 0x33, 0x00));

    // Toggle uppercase / lowercase on selection.
    toolbar->toggleCaseButton()->click();
    QCOMPARE(editor->toPlainText(), QStringLiteral("HELLO WORLD"));
    QCOMPARE(editor->textCursor().selectedText(), QStringLiteral("HELLO WORLD"));

    toolbar->toggleCaseButton()->click();
    QCOMPARE(editor->toPlainText(), QStringLiteral("hello world"));

    // Formatting survived case toggling.
    QVERIFY(editor->currentFormatState().bold);
    QVERIFY(editor->currentFormatState().italic);
    QVERIFY(editor->currentFormatState().underline);

    // Toggle Bold off.
    toolbar->boldButton()->click();
    QVERIFY(!editor->currentFormatState().bold);
    QVERIFY(!toolbar->boldButton()->isChecked());

    // Clear highlight via picker button.
    nextColor = QColor(Qt::transparent);
    toolbar->highlightColorPickerButton()->click();
    QCOMPARE(pickerCallCount, 3);
    QVERIFY(!editor->currentFormatState().highlightColor.isValid());
}

void TestToolbarFormatting::formattingShortcutsWorkWhenToolbarHiddenOrNarrow() {
    MainWindow window;
    window.resize(360, 480);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    NoteEditor* editor = window.noteEditor();
    editor->setFocus();
    editor->insertPlainText(QStringLiteral("shortcut text"));
    editor->selectAll();

    // Unpin/hide toolbar completely and verify Ctrl+B, Ctrl+I, Ctrl+U still toggle formatting.
    window.setToolbarPinned(false);
    QApplication::processEvents();
    QVERIFY(!window.mainToolbar()->isVisible());

    QTest::keyClick(editor, Qt::Key_B, Qt::ControlModifier);
    QVERIFY(editor->currentFormatState().bold);
    QTest::keyClick(editor, Qt::Key_I, Qt::ControlModifier);
    QVERIFY(editor->currentFormatState().italic);
    QTest::keyClick(editor, Qt::Key_U, Qt::ControlModifier);
    QVERIFY(editor->currentFormatState().underline);

    // Toggle back off with the same shortcuts.
    QTest::keyClick(editor, Qt::Key_B, Qt::ControlModifier);
    QVERIFY(!editor->currentFormatState().bold);
    QTest::keyClick(editor, Qt::Key_I, Qt::ControlModifier);
    QVERIFY(!editor->currentFormatState().italic);
    QTest::keyClick(editor, Qt::Key_U, Qt::ControlModifier);
    QVERIFY(!editor->currentFormatState().underline);

    // Zoom shortcuts (Ctrl++ / Ctrl+= / Ctrl+-) work even while toolbar is hidden.
    QCOMPARE(editor->zoomPercent(), 100);
    QTest::keyClick(editor, Qt::Key_Plus, Qt::ControlModifier);
    QCOMPARE(editor->zoomPercent(), 110);
    QTest::keyClick(editor, Qt::Key_Equal, Qt::ControlModifier);
    QCOMPARE(editor->zoomPercent(), 120);
    QTest::keyClick(editor, Qt::Key_Minus, Qt::ControlModifier);
    QCOMPARE(editor->zoomPercent(), 110);
    QTest::keyClick(editor, Qt::Key_Minus, Qt::ControlModifier);
    QCOMPARE(editor->zoomPercent(), 100);
}

void TestToolbarFormatting::typographyFontSizeAndHeadingLevels() {
    MainWindow window;
    MainToolbar* toolbar = window.mainToolbar();
    NoteEditor* editor = window.noteEditor();

    editor->insertPlainText(QStringLiteral("Title Line"));
    editor->selectAll();

    // Switch curated font family to Monospace (index 2).
    toolbar->fontComboBox()->setCurrentIndex(2);
    QCOMPARE(editor->currentFormatState().fontCategory, FontCategory::Monospace);

    // Apply explicit point size 16.
    const int size16Idx = toolbar->fontSizeComboBox()->findData(16);
    QVERIFY(size16Idx >= 0);
    toolbar->fontSizeComboBox()->setCurrentIndex(size16Idx);
    QCOMPARE(editor->currentFormatState().fontPointSize, 16);

    // Heading levels 1, 2, 3, then back to Normal (0).
    for (int level : {1, 2, 3, 0}) {
        const int idx = toolbar->headingComboBox()->findData(level);
        QVERIFY(idx >= 0);
        toolbar->headingComboBox()->setCurrentIndex(idx);
        QCOMPARE(editor->textCursor().block().blockFormat().headingLevel(), level);
        QCOMPARE(editor->currentFormatState().headingLevel, level);
    }

    // Logical font size remains accurate under zoom scaling, and explicit spans/HTML rescale.
    const int size20Idx = toolbar->fontSizeComboBox()->findData(20);
    QVERIFY(size20Idx >= 0);
    editor->setZoomPercent(150);
    toolbar->fontSizeComboBox()->setCurrentIndex(size20Idx);
    QCOMPARE(editor->currentFormatState().fontPointSize, 20);
    QCOMPARE(editor->currentCharFormat().fontPointSize(), 30.0);

    // Changing zoom rescales already-loaded HTML spans while keeping logical size steady
    // (and leaves literal CSS-like user text untouched during zero-clone toLogicalHtml).
    editor->resetZoom();
    editor->loadLogicalHtml(
        QStringLiteral("<body style=\"font-size:11pt;\"><p><span style=\"font-size:11pt;\">Body "
                       "font-size:13.2pt</span></p></body>"));
    editor->selectAll();
    QCOMPARE(editor->currentFormatState().fontPointSize, 11);
    toolbar->zoomInButton()->click(); // 110%
    toolbar->zoomInButton()->click(); // 120%
    QCOMPARE(editor->zoomPercent(), 120);
    QCOMPARE(editor->currentFormatState().fontPointSize, 11);
    QCOMPARE(toolbar->fontSizeComboBox()->currentData().toInt(), 11);
    QVERIFY(qFuzzyCompare(editor->currentCharFormat().fontPointSize(), 11.0 * 1.2));
    const QString logicalHtml = editor->toLogicalHtml();
    QVERIFY(logicalHtml.contains(QStringLiteral("11pt")));
    QVERIFY(logicalHtml.contains(QStringLiteral("Body font-size:13.2pt")));
    QVERIFY(!editor->noteDocument()->isModified());
}

void TestToolbarFormatting::paragraphAlignmentAndIndentation() {
    MainWindow window;
    MainToolbar* toolbar = window.mainToolbar();
    NoteEditor* editor = window.noteEditor();

    editor->insertPlainText(QStringLiteral("Paragraph text"));

    toolbar->alignCenterButton()->click();
    QCOMPARE(editor->currentFormatState().alignment, Qt::AlignHCenter);
    QVERIFY(toolbar->alignCenterButton()->isChecked());
    QVERIFY(!toolbar->alignLeftButton()->isChecked());

    toolbar->alignRightButton()->click();
    QCOMPARE(editor->currentFormatState().alignment, Qt::AlignRight);
    QVERIFY(toolbar->alignRightButton()->isChecked());

    toolbar->alignJustifyButton()->click();
    QCOMPARE(editor->currentFormatState().alignment, Qt::AlignJustify);
    QVERIFY(toolbar->alignJustifyButton()->isChecked());

    toolbar->alignLeftButton()->click();
    QCOMPARE(editor->currentFormatState().alignment, Qt::AlignLeft);
    QVERIFY(toolbar->alignLeftButton()->isChecked());

    // Indent increase & decrease.
    QCOMPARE(editor->currentFormatState().indent, 0);
    QVERIFY(!toolbar->decreaseIndentButton()->isEnabled());

    toolbar->increaseIndentButton()->click();
    toolbar->increaseIndentButton()->click();
    QCOMPARE(editor->currentFormatState().indent, 2);
    QCOMPARE(editor->textCursor().blockFormat().indent(), 2);
    QVERIFY(toolbar->decreaseIndentButton()->isEnabled());

    toolbar->decreaseIndentButton()->click();
    QCOMPARE(editor->currentFormatState().indent, 1);

    toolbar->decreaseIndentButton()->click();
    QCOMPARE(editor->currentFormatState().indent, 0);
    QVERIFY(!toolbar->decreaseIndentButton()->isEnabled());
}

void TestToolbarFormatting::listDropdownSwitchingAndToggle() {
    MainWindow window;
    MainToolbar* toolbar = window.mainToolbar();
    NoteEditor* editor = window.noteEditor();

    editor->insertPlainText(QStringLiteral("Item one"));

    // Bullet list via dropdown action.
    toolbar->bulletListAction()->trigger();
    QCOMPARE(editor->currentFormatState().listStyle, EditorListStyle::Bullet);
    QVERIFY(editor->textCursor().currentList() != nullptr);
    QCOMPARE(editor->textCursor().currentList()->format().style(), QTextListFormat::ListDisc);
    QVERIFY(toolbar->listButton()->isChecked());
    QVERIFY(toolbar->bulletListAction()->isChecked());

    // Switch to arrow list.
    toolbar->arrowListAction()->trigger();
    QCOMPARE(editor->currentFormatState().listStyle, EditorListStyle::Arrow);
    QVERIFY(editor->textCursor().currentList() == nullptr);
    QVERIFY(editor->textCursor().block().text().startsWith(QStringLiteral("\u2192 ")));
    QVERIFY(toolbar->arrowListAction()->isChecked());

    // Switch to numbered list (strips arrow prefix).
    toolbar->numberedListAction()->trigger();
    QCOMPARE(editor->currentFormatState().listStyle, EditorListStyle::Numbered);
    QVERIFY(editor->textCursor().currentList() != nullptr);
    QCOMPARE(editor->textCursor().currentList()->format().style(), QTextListFormat::ListDecimal);
    QVERIFY(!editor->textCursor().block().text().startsWith(QStringLiteral("\u2192 ")));
    QCOMPARE(editor->textCursor().block().text(), QStringLiteral("Item one"));

    // Clicking the main list button toggles off the current numbered list.
    toolbar->listButton()->click();
    QCOMPARE(editor->currentFormatState().listStyle, EditorListStyle::None);
    QVERIFY(editor->textCursor().currentList() == nullptr);
    QVERIFY(!toolbar->listButton()->isChecked());

    // Clicking it again toggles back on the last chosen list style (numbered).
    toolbar->listButton()->click();
    QCOMPARE(editor->currentFormatState().listStyle, EditorListStyle::Numbered);

    // Explicit None action removes list.
    toolbar->removeListAction()->trigger();
    QCOMPARE(editor->currentFormatState().listStyle, EditorListStyle::None);
}

void TestToolbarFormatting::zoomControlsAndBoundsPreserveDocumentState() {
    MainWindow window;
    MainToolbar* toolbar = window.mainToolbar();
    NoteEditor* editor = window.noteEditor();

    QSignalSpy zoomSpy(editor, &NoteEditor::zoomPercentChanged);

    editor->noteDocument()->setModified(false);
    QCOMPARE(editor->zoomPercent(), 100);
    QCOMPARE(toolbar->zoomResetButton()->text(), QStringLiteral("100%"));

    toolbar->zoomInButton()->click();
    QCOMPARE(editor->zoomPercent(), 110);
    QCOMPARE(toolbar->zoomResetButton()->text(), QStringLiteral("110%"));
    QVERIFY(!editor->noteDocument()->isModified());
    QCOMPARE(zoomSpy.count(), 1);

    toolbar->zoomOutButton()->click();
    QCOMPARE(editor->zoomPercent(), 100);
    QCOMPARE(toolbar->zoomResetButton()->text(), QStringLiteral("100%"));

    // Clamp upper bound at 200%.
    for (int i = 0; i < 15; ++i) {
        toolbar->zoomInButton()->click();
    }
    QCOMPARE(editor->zoomPercent(), 200);
    QCOMPARE(toolbar->zoomResetButton()->text(), QStringLiteral("200%"));
    QVERIFY(!toolbar->zoomInButton()->isEnabled());

    // Reset back to 100%.
    toolbar->zoomResetButton()->click();
    QCOMPARE(editor->zoomPercent(), 100);
    QCOMPARE(toolbar->zoomResetButton()->text(), QStringLiteral("100%"));
    QVERIFY(toolbar->zoomInButton()->isEnabled());

    // Clamp lower bound at 50%.
    for (int i = 0; i < 10; ++i) {
        toolbar->zoomOutButton()->click();
    }
    QCOMPARE(editor->zoomPercent(), 50);
    QCOMPARE(toolbar->zoomResetButton()->text(), QStringLiteral("50%"));
    QVERIFY(!toolbar->zoomOutButton()->isEnabled());
    QVERIFY(!editor->noteDocument()->isModified());
}

void TestToolbarFormatting::undoRedoScopedToDocumentNotSidebarTree() {
    MainWindow window;
    MainToolbar* toolbar = window.mainToolbar();
    NoteEditor* editor = window.noteEditor();
    NodeTreeModel* tree = window.nodeTreeModel();

    std::vector<NodeMeta> nodes;
    NodeMeta n1;
    n1.id = 1;
    n1.title = QStringLiteral("Root Note");
    n1.sortOrder = 0;
    nodes.push_back(n1);
    tree->resetFromMetadata(nodes);

    editor->insertPlainText(QStringLiteral("Draft"));
    editor->selectAll();
    toolbar->boldButton()->click();

    toolbar->undoButton()->click();
    QVERIFY(!editor->currentFormatState().bold);
    QCOMPARE(tree->rowCount(), 1);
    QCOMPARE(tree->titleForNodeId(1), QStringLiteral("Root Note"));

    toolbar->undoButton()->click();
    QVERIFY(editor->toPlainText().isEmpty());
    QCOMPARE(tree->rowCount(), 1);
    QCOMPARE(tree->titleForNodeId(1), QStringLiteral("Root Note"));

    toolbar->redoButton()->click();
    QCOMPARE(editor->toPlainText(), QStringLiteral("Draft"));
    QCOMPARE(tree->rowCount(), 1);
}

void TestToolbarFormatting::colorPickersCloseOnOutsideClickAndRestoreFocus() {
    MainWindow window;
    window.resize(1024, 640);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    MainToolbar* toolbar = window.mainToolbar();
    NoteEditor* editor = window.noteEditor();
    const QColor initialTextColor = toolbar->lastTextColor();
    const QColor initialHighlightColor = toolbar->lastHighlightColor();

    auto testOutsideClickDismiss = [&](QToolButton* pickerBtn, const QString& expectedTitle) {
        bool sawPopupDialog = false;
        QString seenTitle;
        QTimer::singleShot(50, &window, [&]() {
            auto* dialog = window.findChild<QColorDialog*>(QStringLiteral("colorPickerDialog"));
            if (dialog == nullptr) {
                return;
            }
            sawPopupDialog = dialog->windowFlags().testFlag(Qt::Popup) &&
                             dialog->testOption(QColorDialog::DontUseNativeDialog);
            seenTitle = dialog->windowTitle();

            // Send a left mouse press far outside the popup dialog to dismiss it.
            const QPoint outsideGlobal = dialog->geometry().topLeft() - QPoint(40, 40);
            const QPoint outsideLocal = dialog->mapFromGlobal(outsideGlobal);
            QMouseEvent press(QEvent::MouseButtonPress, QPointF(outsideLocal),
                              QPointF(outsideGlobal), Qt::LeftButton, Qt::LeftButton,
                              Qt::NoModifier);
            QApplication::sendEvent(dialog, &press);
        });

        pickerBtn->click();
        QApplication::processEvents();

        QVERIFY(sawPopupDialog);
        QCOMPARE(seenTitle, expectedTitle);
        QVERIFY(editor->hasFocus());
    };

    testOutsideClickDismiss(toolbar->textColorPickerButton(), QStringLiteral("Text Color"));
    QCOMPARE(toolbar->lastTextColor(), initialTextColor);

    testOutsideClickDismiss(toolbar->highlightColorPickerButton(),
                            QStringLiteral("Highlight Color"));
    QCOMPARE(toolbar->lastHighlightColor(), initialHighlightColor);
}

QTEST_MAIN(TestToolbarFormatting)
#include "test_toolbar_formatting.moc"
