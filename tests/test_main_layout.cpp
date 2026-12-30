#include "ui/MainToolbar.h"
#include "ui/MainWindow.h"
#include "ui/NoteEditor.h"
#include "ui/TrashDialog.h"

#include <QAction>
#include <QColor>
#include <QHoverEvent>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPalette>
#include <QPointF>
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
    void toolbarScalesProportionallyOnSingleRowAndLocksMinWidth();
    void sidebarToggleButtonHoverAndAutoHideBelow400();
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

void TestMainLayout::toolbarScalesProportionallyOnSingleRowAndLocksMinWidth() {
    ste::MainWindow window;
    window.resize(1600, 720);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    ste::MainToolbar* toolbar = window.mainToolbar();
    QVERIFY(toolbar != nullptr);

    // Wide window: single row at full scale (36px height, 30px buttons, 24px icons).
    QCOMPARE(toolbar->rowCount(), 1);
    QCOMPARE(toolbar->currentScale(), 1.0);
    QCOMPARE(toolbar->height(), ste::MainToolbar::kToolbarRowHeight);
    QCOMPARE(ste::MainToolbar::kToolbarRowHeight, 36);
    QCOMPARE(ste::MainToolbar::kIconLogicalSize, 24);
    QCOMPARE(toolbar->hamburgerButton()->width(), ste::MainToolbar::kCompactButtonSize);

    // Watch a visible button to ensure save-status updates and resizing never hide/re-show it.
    struct HideDetector : QObject {
        int hideCount = 0;
        bool eventFilter(QObject*, QEvent* ev) override {
            if (ev->type() == QEvent::Hide) {
                ++hideCount;
            }
            return false;
        }
    } hideDetector;
    toolbar->boldButton()->installEventFilter(&hideDetector);
    auto* searchContainer = toolbar->findChild<QWidget*>(QStringLiteral("searchContainer"));
    QVERIFY(searchContainer != nullptr);
    searchContainer->installEventFilter(&hideDetector);

    toolbar->setSaveStatus(ste::SessionController::SaveState::Dirty);
    toolbar->setSaveStatus(ste::SessionController::SaveState::Saving);
    toolbar->setSaveStatus(ste::SessionController::SaveState::Saved,
                           QDateTime::currentDateTimeUtc());
    QApplication::processEvents();
    QCOMPARE(hideDetector.hideCount, 0);

    // Narrower window (1024px): wraps to 2 rows at FULL 100% scale (no shrinking yet!).
    window.resize(1024, 720);
    QApplication::processEvents();
    QCOMPARE(toolbar->rowCount(), 2);
    QCOMPARE(toolbar->currentScale(), 1.0);
    QCOMPARE(toolbar->height(), ste::MainToolbar::kToolbarRowHeight * 2);
    QCOMPARE(toolbar->hamburgerButton()->width(), ste::MainToolbar::kCompactButtonSize);
    QVERIFY(searchContainer->isVisible());
    QVERIFY(searchContainer->y() >= ste::MainToolbar::kToolbarRowHeight);
    QVERIFY(toolbar->pinButton()->isVisible());
    QVERIFY(toolbar->pinButton()->geometry().right() <= toolbar->width());
    QCOMPARE(hideDetector.hideCount, 0);

    // Even narrower (600px): stays on 2 rows and NOW scales proportionally without hiding items.
    window.resize(600, 720);
    QApplication::processEvents();
    QCOMPARE(toolbar->rowCount(), 2);
    QVERIFY(toolbar->currentScale() < 1.0);
    QVERIFY(toolbar->height() < ste::MainToolbar::kToolbarRowHeight * 2);
    QVERIFY(toolbar->hamburgerButton()->width() < ste::MainToolbar::kCompactButtonSize);
    QVERIFY(searchContainer->isVisible());
    QVERIFY(toolbar->pinButton()->isVisible());
    QCOMPARE(hideDetector.hideCount, 0);

    // Window locks to 2-row toolbar minimum usable width (~half of 1-row width).
    const int expectedMinW = toolbar->minimumUsableWidth();
    QCOMPARE(window.minimumWidth(), expectedMinW);
    QVERIFY(expectedMinW < 500);
    window.resize(300, 480);
    QApplication::processEvents();
    QVERIFY(window.width() >= expectedMinW);
    QCOMPARE(toolbar->rowCount(), 2);
    QVERIFY(toolbar->hamburgerButton()->width() >= ste::MainToolbar::kMinCompactButtonSize);
    QVERIFY(searchContainer->isVisible());
    QVERIFY(toolbar->pinButton()->isVisible());
    QCOMPARE(hideDetector.hideCount, 0);

    toolbar->boldButton()->removeEventFilter(&hideDetector);
    searchContainer->removeEventFilter(&hideDetector);
}

void TestMainLayout::sidebarToggleButtonHoverAndAutoHideBelow400() {
    ste::MainWindow window;
    window.resize(1280, 720);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    // Sidebar minimum width reduced by 20% from 180px to 144px.
    QCOMPARE(window.sidebarSplitter()->minimumWidth(), 144);

    QToolButton* toggleBtn = window.sidebarToggleButton();
    QVERIFY(toggleBtn != nullptr);
    QVERIFY(window.isSidebarVisible());
    QVERIFY(!toggleBtn->isVisible());
    QCOMPARE(toggleBtn->width(), 30);

    auto* mainSplitter = qobject_cast<QSplitter*>(window.centralWidget());
    QVERIFY(mainSplitter != nullptr);
    const int edgeY = mainSplitter->y() + 40;

    // Sidebar toggle button has 50% transparency styling.
    QVERIFY(window.styleSheet().contains(QStringLiteral("rgba(13, 13, 13, 128)")));

    // Hovering left edge (x <= 30) reveals the full-height toggle button immediately.
    const QPointF edgeLocal(10.0, static_cast<qreal>(edgeY));
    QMouseEvent moveIn(QEvent::MouseMove, edgeLocal, window.mapToGlobal(edgeLocal), Qt::NoButton,
                       Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(&window, &moveIn);
    QApplication::processEvents();
    QVERIFY(toggleBtn->isVisible());
    QCOMPARE(toggleBtn->x(), 0);
    QCOMPARE(toggleBtn->width(), 30);
    QCOMPARE(toggleBtn->height(), mainSplitter->height());
    QCOMPARE(toggleBtn->toolTip(), QStringLiteral("Hide sidebar"));

    // Clicking hides the sidebar and switches icon/tooltip to reveal mode.
    toggleBtn->click();
    QApplication::processEvents();
    QVERIFY(!window.isSidebarVisible());
    QVERIFY(!window.sidebarSplitter()->isVisible());
    QCOMPARE(toggleBtn->toolTip(), QStringLiteral("Show sidebar"));

    // Moving mouse away hides the toggle button immediately.
    const QPointF awayLocal(200.0, static_cast<qreal>(edgeY));
    QMouseEvent moveOut(QEvent::MouseMove, awayLocal, window.mapToGlobal(awayLocal), Qt::NoButton,
                        Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(&window, &moveOut);
    QApplication::processEvents();
    QVERIFY(!toggleBtn->isVisible());

    // Hovering left edge again reveals it and clicking restores the sidebar.
    QApplication::sendEvent(&window, &moveIn);
    QApplication::processEvents();
    QVERIFY(toggleBtn->isVisible());
    toggleBtn->click();
    QApplication::processEvents();
    QVERIFY(window.isSidebarVisible());
    QVERIFY(window.sidebarSplitter()->isVisible());

    // Auto-hide sidebar when forced below 400px window width.
    window.setMinimumWidth(0);
    window.resize(360, 480);
    QApplication::processEvents();
    QVERIFY(!window.isSidebarVisible());
    QVERIFY(!window.sidebarSplitter()->isVisible());
}

void TestMainLayout::layoutResizesCleanlyInNarrowWindow() {
    ste::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    auto* mainSplitter = qobject_cast<QSplitter*>(window.centralWidget());
    QVERIFY(mainSplitter != nullptr);

    // Resize down to minimum usable width (clamped from 360).
    window.resize(360, 480);
    QApplication::processEvents();

    QVERIFY(window.width() >= window.minimumWidth());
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
