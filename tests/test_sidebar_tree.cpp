#include "models/NodeTreeModel.h"
#include "ui/MainWindow.h"

#include <QAbstractItemView>
#include <QColor>
#include <QPalette>
#include <QSplitter>
#include <QTreeView>
#include <QtTest>

#include <optional>
#include <vector>

class TestSidebarTree : public QObject {
    Q_OBJECT

private slots:
    void mountsSidebarTreeViewWithDarkTheme();
    void displaysPopulatedHierarchy();
};

void TestSidebarTree::mountsSidebarTreeViewWithDarkTheme() {
    ste::MainWindow window;

    QCOMPARE(window.palette().color(QPalette::Window), QColor(Qt::black));
    QCOMPARE(window.palette().color(QPalette::Base), QColor(Qt::black));

    auto* splitter = qobject_cast<QSplitter*>(window.centralWidget());
    QVERIFY(splitter != nullptr);
    QCOMPARE(splitter->orientation(), Qt::Horizontal);
    QCOMPARE(splitter->count(), 2);

    QTreeView* treeView = window.sidebarTreeView();
    ste::NodeTreeModel* model = window.nodeTreeModel();
    QVERIFY(treeView != nullptr);
    QVERIFY(model != nullptr);
    QCOMPARE(splitter->widget(0), treeView);
    QCOMPARE(treeView->model(), model);
    QVERIFY(treeView->isHeaderHidden());
    QCOMPARE(treeView->selectionMode(), QAbstractItemView::SingleSelection);
}

void TestSidebarTree::displaysPopulatedHierarchy() {
    ste::MainWindow window;

    ste::NodeMeta rootA;
    rootA.id = 1;
    rootA.sortOrder = 0;
    rootA.title = QStringLiteral("Work");

    ste::NodeMeta childA1;
    childA1.id = 2;
    childA1.parentId = 1;
    childA1.sortOrder = 0;
    childA1.title = QStringLiteral("Specs");

    ste::NodeMeta rootB;
    rootB.id = 3;
    rootB.sortOrder = 1;
    rootB.title = QStringLiteral("Personal");

    window.nodeTreeModel()->resetFromMetadata({rootA, childA1, rootB});
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    QTreeView* treeView = window.sidebarTreeView();
    const QModelIndex rootAIdx = window.nodeTreeModel()->indexForNodeId(1);
    const QModelIndex childA1Idx = window.nodeTreeModel()->indexForNodeId(2);
    const QModelIndex rootBIdx = window.nodeTreeModel()->indexForNodeId(3);

    QVERIFY(rootAIdx.isValid());
    QVERIFY(childA1Idx.isValid());
    QVERIFY(rootBIdx.isValid());

    treeView->expand(rootAIdx);
    QVERIFY(treeView->isExpanded(rootAIdx));
    QCOMPARE(treeView->model()->rowCount(), 2);
    QCOMPARE(treeView->model()->rowCount(rootAIdx), 1);
    QCOMPARE(treeView->model()->data(childA1Idx, Qt::DisplayRole).toString(),
             QStringLiteral("Specs"));
}

QTEST_MAIN(TestSidebarTree)
#include "test_sidebar_tree.moc"
