#include "ui/MainToolbar.h"
#include "ui/MainWindow.h"
#include "ui/NoteEditor.h"
#include "ui/TrashDialog.h"

#include <QAction>
#include <QColor>
#include <QMenu>
#include <QMenuBar>
#include <QPalette>
#include <QSignalSpy>
#include <QSplitter>
#include <QStringList>
#include <QToolBar>
#include <QToolButton>
#include <QTreeView>
#include <QWidget>
#include <QtTest>

namespace {

QList<QAction*> nonSeparatorActions(const QMenu* menu) {
    QList<QAction*> result;
    for (QAction* action : menu->actions()) {
        if (!action->isSeparator()) {
            result.append(action);
        }
    }
    return result;
}

} // namespace

class TestMainLayout : public QObject {
    Q_OBJECT

private slots:
    void usesThreeElementBlackLayoutWithoutMenuBar();
    void toolbarHamburgerMenuContainsAllGlobalActionsInOrder();
    void pinToggleHidesToolbarAndRevealButtonRestoresIt();
    void layoutResizesCleanlyInNarrowWindow();
    void hamburgerTrashActionOpensTrashDialog();
};

void TestMainLayout::usesThreeElementBlackLayoutWithoutMenuBar() {
    ste::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    // FR-01 / FR-08: no traditional menu bar.
    QCOMPARE(window.findChildren<QMenuBar*>().size(), 0);

    // Single top toolbar.
    const QList<QToolBar*> toolBars = window.findChildren<QToolBar*>();
    QCOMPARE(toolBars.size(), 1);
    ste::MainToolbar* toolbar = window.mainToolbar();
    QVERIFY(toolbar != nullptr);
    QCOMPARE(toolBars.first(), toolbar);
    QCOMPARE(window.toolBarArea(toolbar), Qt::TopToolBarArea);
    QVERIFY(!toolbar->isMovable());
    QVERIFY(!toolbar->isFloatable());
    QVERIFY(toolbar->isVisible());

    // FR-04: fixed pure-black background theme.
    QCOMPARE(window.palette().color(QPalette::Window), QColor(Qt::black));
    QCOMPARE(toolbar->palette().color(QPalette::Window), QColor(Qt::black));
    QCOMPARE(window.sidebarTreeView()->palette().color(QPalette::Base), QColor(Qt::black));

    // FR-08: 3-element layout (top toolbar, left sidebar with tree + hidden heading slot, editor).
    auto* mainSplitter = qobject_cast<QSplitter*>(window.centralWidget());
    QVERIFY(mainSplitter != nullptr);
    QCOMPARE(mainSplitter->orientation(), Qt::Horizontal);
    QCOMPARE(mainSplitter->count(), 2);

    QSplitter* sidebarSplitter = window.sidebarSplitter();
    QVERIFY(sidebarSplitter != nullptr);
    QCOMPARE(mainSplitter->widget(0), sidebarSplitter);
    QCOMPARE(sidebarSplitter->orientation(), Qt::Vertical);
    QCOMPARE(sidebarSplitter->count(), 2);
    QCOMPARE(sidebarSplitter->widget(0), window.sidebarTreeView());
    QCOMPARE(sidebarSplitter->widget(1), window.headingIndexContainer());
    QVERIFY(!window.headingIndexContainer()->isVisible());

    auto* editor = qobject_cast<ste::NoteEditor*>(mainSplitter->widget(1));
    QVERIFY(editor != nullptr);
    QCOMPARE(editor, window.noteEditor());
    QCOMPARE(editor->objectName(), QStringLiteral("noteEditor"));
    QCOMPARE(editor->palette().color(QPalette::Window), QColor(Qt::black));
    QCOMPARE(editor->palette().color(QPalette::Base), QColor(Qt::black));

    // Discreet reveal button starts hidden while toolbar is pinned.
    QVERIFY(window.isToolbarPinned());
    QVERIFY(window.toolbarRevealButton() != nullptr);
    QVERIFY(!window.toolbarRevealButton()->isVisible());
}

void TestMainLayout::toolbarHamburgerMenuContainsAllGlobalActionsInOrder() {
    ste::MainWindow window;
    ste::MainToolbar* toolbar = window.mainToolbar();
    QVERIFY(toolbar != nullptr);

    QToolButton* hamburgerButton = toolbar->hamburgerButton();
    QMenu* menu = toolbar->hamburgerMenu();
    QVERIFY(hamburgerButton != nullptr);
    QVERIFY(menu != nullptr);
    QCOMPARE(hamburgerButton->menu(), menu);

    const QList<QAction*> actions = nonSeparatorActions(menu);
    QCOMPARE(actions.size(), 8);

    const QStringList expectedObjectNames = {
        QStringLiteral("newFileAction"),   QStringLiteral("openFileAction"),
        QStringLiteral("saveFileAction"),  QStringLiteral("saveAsAction"),
        QStringLiteral("exportPdfAction"), QStringLiteral("exportDatabaseAction"),
        QStringLiteral("trashAction"),     QStringLiteral("settingsAction"),
    };
    const QStringList expectedLabels = {
        QStringLiteral("New File"),
        QStringLiteral("Open File"),
        QStringLiteral("Save File"),
        QStringLiteral("Save As"),
        QStringLiteral("Export Page to PDF"),
        QStringLiteral("Export Database (.db)"),
        QStringLiteral("Trash"),
        QStringLiteral("Settings"),
    };

    for (int i = 0; i < 8; ++i) {
        QCOMPARE(actions.at(i)->objectName(), expectedObjectNames.at(i));
        QCOMPARE(actions.at(i)->text(), expectedLabels.at(i));
    }

    // Verify MainWindow::openTrashAction() points to the hamburger menu's Trash action.
    QCOMPARE(window.openTrashAction(), toolbar->trashAction());

    // Verify each action emits its dedicated signal.
    QSignalSpy newFileSpy(toolbar, &ste::MainToolbar::newFileRequested);
    QSignalSpy openFileSpy(toolbar, &ste::MainToolbar::openFileRequested);
    QSignalSpy saveFileSpy(toolbar, &ste::MainToolbar::saveFileRequested);
    QSignalSpy saveAsSpy(toolbar, &ste::MainToolbar::saveAsRequested);
    QSignalSpy exportPdfSpy(toolbar, &ste::MainToolbar::exportPdfRequested);
    QSignalSpy exportDbSpy(toolbar, &ste::MainToolbar::exportDatabaseRequested);
    QSignalSpy trashSpy(toolbar, &ste::MainToolbar::trashRequested);
    QSignalSpy settingsSpy(toolbar, &ste::MainToolbar::settingsRequested);

    toolbar->newFileAction()->trigger();
    toolbar->openFileAction()->trigger();
    toolbar->saveFileAction()->trigger();
    toolbar->saveAsAction()->trigger();
    toolbar->exportPdfAction()->trigger();
    toolbar->exportDatabaseAction()->trigger();
    toolbar->trashAction()->trigger();
    toolbar->settingsAction()->trigger();

    QCOMPARE(newFileSpy.count(), 1);
    QCOMPARE(openFileSpy.count(), 1);
    QCOMPARE(saveFileSpy.count(), 1);
    QCOMPARE(saveAsSpy.count(), 1);
    QCOMPARE(exportPdfSpy.count(), 1);
    QCOMPARE(exportDbSpy.count(), 1);
    QCOMPARE(trashSpy.count(), 1);
    QCOMPARE(settingsSpy.count(), 1);
}

void TestMainLayout::pinToggleHidesToolbarAndRevealButtonRestoresIt() {
    ste::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    ste::MainToolbar* toolbar = window.mainToolbar();
    QToolButton* pinButton = toolbar->pinButton();
    QToolButton* revealButton = window.toolbarRevealButton();
    QVERIFY(pinButton != nullptr);
    QVERIFY(revealButton != nullptr);

    QVERIFY(toolbar->isVisible());
    QVERIFY(toolbar->isPinned());
    QVERIFY(pinButton->isChecked());
    QVERIFY(!revealButton->isVisible());

    QSignalSpy pinSpy(toolbar, &ste::MainToolbar::pinToggled);

    // Unpin hides toolbar and shows discreet corner reveal button.
    pinButton->click();
    QApplication::processEvents();

    QCOMPARE(pinSpy.count(), 1);
    QCOMPARE(pinSpy.at(0).at(0).toBool(), false);
    QVERIFY(!toolbar->isVisible());
    QVERIFY(!toolbar->isPinned());
    QVERIFY(!window.isToolbarPinned());
    QVERIFY(revealButton->isVisible());
    QVERIFY(revealButton->x() >= window.width() - revealButton->width() - 16);
    QVERIFY(revealButton->y() <= 16);

    // Clicking the reveal button restores the toolbar and re-checks the pin button.
    revealButton->click();
    QApplication::processEvents();

    QVERIFY(toolbar->isVisible());
    QVERIFY(toolbar->isPinned());
    QVERIFY(pinButton->isChecked());
    QVERIFY(window.isToolbarPinned());
    QVERIFY(!revealButton->isVisible());
}

void TestMainLayout::layoutResizesCleanlyInNarrowWindow() {
    ste::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    auto* mainSplitter = qobject_cast<QSplitter*>(window.centralWidget());
    QVERIFY(mainSplitter != nullptr);

    // Resize to a narrow window (FR-06).
    window.resize(360, 480);
    QApplication::processEvents();

    QVERIFY(window.mainToolbar()->isVisible());
    QCOMPARE(window.mainToolbar()->width(), window.width());
    QVERIFY(mainSplitter->count() == 2);
    const QList<int> narrowSizes = mainSplitter->sizes();
    QCOMPARE(narrowSizes.size(), 2);
    QVERIFY(narrowSizes.at(0) > 0);
    QVERIFY(narrowSizes.at(1) > 0);

    // Ensure reveal button tracks top-right corner cleanly when toolbar is hidden at narrow width.
    window.setToolbarPinned(false);
    QApplication::processEvents();
    QToolButton* revealButton = window.toolbarRevealButton();
    QVERIFY(revealButton->isVisible());
    QVERIFY(revealButton->geometry().right() < window.width());

    // Resize back to wide and confirm toolbar restores full width cleanly.
    window.setToolbarPinned(true);
    window.resize(1280, 720);
    QApplication::processEvents();
    QCOMPARE(window.mainToolbar()->width(), window.width());
    QVERIFY(mainSplitter->sizes().at(1) > mainSplitter->sizes().at(0));
}

void TestMainLayout::hamburgerTrashActionOpensTrashDialog() {
    ste::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    QVERIFY(window.trashDialog() == nullptr);
    window.mainToolbar()->trashAction()->trigger();
    QApplication::processEvents();

    ste::TrashDialog* dialog = window.trashDialog();
    QVERIFY(dialog != nullptr);
    QVERIFY(dialog->isVisible());
}

QTEST_MAIN(TestMainLayout)
#include "test_main_layout.moc"
