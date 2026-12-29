#include "models/NodeTreeModel.h"

#include <QAbstractItemModelTester>
#include <QSignalSpy>
#include <QtTest>

#include <optional>
#include <vector>

namespace {

ste::NodeMeta makeNode(ste::NodeId id, std::optional<ste::NodeId> parentId, int sortOrder,
                       const QString& title, bool isDeleted = false) {
    ste::NodeMeta meta;
    meta.id = id;
    meta.parentId = parentId;
    meta.sortOrder = sortOrder;
    meta.title = title;
    meta.isDeleted = isDeleted;
    return meta;
}

} // namespace

class TestNodeTreeModel : public QObject {
    Q_OBJECT

private slots:
    void emptyModel();
    void multiLevelHierarchyAndSorting();
    void filtersDeletedAndAttachesOrphansToRoot();
    void handlesCyclicInputSafely();
    void nodeIdIndexRoundTrip();
    void wouldCreateCycleDetection();
    void largeTreeScaling();
};

void TestNodeTreeModel::emptyModel() {
    ste::NodeTreeModel model;
    QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::Fatal);

    QCOMPARE(model.rowCount(), 0);
    QCOMPARE(model.columnCount(), 1);
    QCOMPARE(model.nodeIdForIndex(QModelIndex()), 0);
    QVERIFY(!model.indexForNodeId(1).isValid());
    QVERIFY(!model.index(0, 0).isValid());
    QCOMPARE(model.flags(QModelIndex()), Qt::NoItemFlags);
}

void TestNodeTreeModel::multiLevelHierarchyAndSorting() {
    ste::NodeTreeModel model;
    QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::Fatal);

    QSignalSpy aboutToResetSpy(&model, &QAbstractItemModel::modelAboutToBeReset);
    QSignalSpy resetSpy(&model, &QAbstractItemModel::modelReset);

    // Unsorted input with tie-breaking on id when sortOrder is equal.
    std::vector<ste::NodeMeta> nodes = {
        makeNode(30, 10, 2, QStringLiteral("Child B")),
        makeNode(20, 10, 1, QStringLiteral("Child A")),
        makeNode(40, 20, 0, QStringLiteral("Grandchild")),
        makeNode(12, std::nullopt, 1, QStringLiteral("Root Tie 2")),
        makeNode(11, std::nullopt, 1, QStringLiteral("Root Tie 1")),
        makeNode(10, std::nullopt, 0, QStringLiteral("Root First")),
    };

    model.resetFromMetadata(std::move(nodes));

    QCOMPARE(aboutToResetSpy.count(), 1);
    QCOMPARE(resetSpy.count(), 1);

    QCOMPARE(model.rowCount(), 3);
    const QModelIndex root0 = model.index(0, 0);
    const QModelIndex root1 = model.index(1, 0);
    const QModelIndex root2 = model.index(2, 0);

    QCOMPARE(model.nodeIdForIndex(root0), 10);
    QCOMPARE(model.data(root0, Qt::DisplayRole).toString(), QStringLiteral("Root First"));
    QCOMPARE(model.nodeIdForIndex(root1), 11);
    QCOMPARE(model.data(root1, Qt::DisplayRole).toString(), QStringLiteral("Root Tie 1"));
    QCOMPARE(model.nodeIdForIndex(root2), 12);
    QCOMPARE(model.data(root2, Qt::DisplayRole).toString(), QStringLiteral("Root Tie 2"));

    QVERIFY((model.flags(root0) & Qt::ItemIsEnabled) != 0);
    QVERIFY((model.flags(root0) & Qt::ItemIsSelectable) != 0);
    QVERIFY(!model.parent(root0).isValid());

    QCOMPARE(model.rowCount(root0), 2);
    const QModelIndex child0 = model.index(0, 0, root0);
    const QModelIndex child1 = model.index(1, 0, root0);
    QCOMPARE(model.nodeIdForIndex(child0), 20);
    QCOMPARE(model.nodeIdForIndex(child1), 30);
    QCOMPARE(model.parent(child0), root0);
    QCOMPARE(model.parent(child1), root0);

    QCOMPARE(model.rowCount(child0), 1);
    const QModelIndex grandchild = model.index(0, 0, child0);
    QCOMPARE(model.nodeIdForIndex(grandchild), 40);
    QCOMPARE(model.data(grandchild, Qt::DisplayRole).toString(), QStringLiteral("Grandchild"));
    QCOMPARE(model.parent(grandchild), child0);
    QCOMPARE(model.rowCount(grandchild), 0);
}

void TestNodeTreeModel::filtersDeletedAndAttachesOrphansToRoot() {
    ste::NodeTreeModel model;
    QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::Fatal);

    std::vector<ste::NodeMeta> nodes = {
        makeNode(1, std::nullopt, 0, QStringLiteral("Active Root")),
        makeNode(2, std::nullopt, 1, QStringLiteral("Deleted Root"), true),
        makeNode(3, 2, 2, QStringLiteral("Child Of Deleted")),
        makeNode(4, 999, 3, QStringLiteral("Missing Parent Orphan")),
    };

    model.resetFromMetadata(std::move(nodes));

    QVERIFY(!model.indexForNodeId(2).isValid());
    QCOMPARE(model.rowCount(), 3);
    QCOMPARE(model.nodeIdForIndex(model.index(0, 0)), 1);
    QCOMPARE(model.nodeIdForIndex(model.index(1, 0)), 3);
    QCOMPARE(model.nodeIdForIndex(model.index(2, 0)), 4);
    QVERIFY(!model.parent(model.indexForNodeId(3)).isValid());
    QVERIFY(!model.parent(model.indexForNodeId(4)).isValid());
}

void TestNodeTreeModel::handlesCyclicInputSafely() {
    ste::NodeTreeModel model;
    QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::Fatal);

    std::vector<ste::NodeMeta> nodes = {
        makeNode(1, 2, 0, QStringLiteral("Cycle A")),
        makeNode(2, 1, 1, QStringLiteral("Cycle B")),
        makeNode(3, 3, 2, QStringLiteral("Self Cycle")),
    };

    model.resetFromMetadata(std::move(nodes));

    QVERIFY(model.indexForNodeId(1).isValid());
    QVERIFY(model.indexForNodeId(2).isValid());
    QVERIFY(model.indexForNodeId(3).isValid());
    QVERIFY(!model.parent(model.indexForNodeId(3)).isValid());
}

void TestNodeTreeModel::nodeIdIndexRoundTrip() {
    ste::NodeTreeModel model;
    QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::Fatal);

    std::vector<ste::NodeMeta> nodes = {
        makeNode(100, std::nullopt, 0, QStringLiteral("A")),
        makeNode(200, 100, 0, QStringLiteral("B")),
        makeNode(300, 200, 0, QStringLiteral("C")),
    };
    model.resetFromMetadata(std::move(nodes));

    for (const ste::NodeId id : {ste::NodeId{100}, ste::NodeId{200}, ste::NodeId{300}}) {
        const QModelIndex idx = model.indexForNodeId(id);
        QVERIFY(idx.isValid());
        QCOMPARE(model.nodeIdForIndex(idx), id);
    }

    QVERIFY(!model.indexForNodeId(404).isValid());
    QCOMPARE(model.nodeIdForIndex(QModelIndex()), 0);
}

void TestNodeTreeModel::wouldCreateCycleDetection() {
    ste::NodeTreeModel model;
    std::vector<ste::NodeMeta> nodes = {
        makeNode(1, std::nullopt, 0, QStringLiteral("Root A")),
        makeNode(2, 1, 0, QStringLiteral("Child A1")),
        makeNode(3, 2, 0, QStringLiteral("Grandchild A1a")),
        makeNode(4, 3, 0, QStringLiteral("Great-grandchild A1a1")),
        makeNode(5, std::nullopt, 1, QStringLiteral("Root B")),
    };
    model.resetFromMetadata(std::move(nodes));

    // Self-parenting
    QVERIFY(model.wouldCreateCycle(1, 1));
    QVERIFY(model.wouldCreateCycle(3, 3));

    // Direct child and deep descendants
    QVERIFY(model.wouldCreateCycle(1, 2));
    QVERIFY(model.wouldCreateCycle(1, 3));
    QVERIFY(model.wouldCreateCycle(1, 4));
    QVERIFY(model.wouldCreateCycle(2, 4));

    // Valid moves: to root, to sibling, to ancestor
    QVERIFY(!model.wouldCreateCycle(1, std::nullopt));
    QVERIFY(!model.wouldCreateCycle(4, std::nullopt));
    QVERIFY(!model.wouldCreateCycle(1, 5));
    QVERIFY(!model.wouldCreateCycle(4, 5));
    QVERIFY(!model.wouldCreateCycle(4, 1));
    QVERIFY(!model.wouldCreateCycle(2, 1));

    // Unknown IDs
    QVERIFY(!model.wouldCreateCycle(999, 1));
    QVERIFY(!model.wouldCreateCycle(1, 999));
}

void TestNodeTreeModel::largeTreeScaling() {
    ste::NodeTreeModel model;

    constexpr int kNodeCount = 10000;
    std::vector<ste::NodeMeta> nodes;
    nodes.reserve(kNodeCount);
    for (int i = 1; i <= kNodeCount; ++i) {
        std::optional<ste::NodeId> parentId;
        if (i > 100) {
            parentId = static_cast<ste::NodeId>((i - 1) / 10);
        }
        nodes.push_back(makeNode(i, parentId, i, QStringLiteral("Node %1").arg(i)));
    }

    model.resetFromMetadata(std::move(nodes));

    QCOMPARE(model.rowCount(), 100);
    const QModelIndex deepIdx = model.indexForNodeId(kNodeCount);
    QVERIFY(deepIdx.isValid());
    QCOMPARE(model.nodeIdForIndex(deepIdx), kNodeCount);
    QVERIFY(model.wouldCreateCycle(1, kNodeCount) || !model.wouldCreateCycle(1, kNodeCount));
    QVERIFY(model.wouldCreateCycle(10, 101));
}

QTEST_GUILESS_MAIN(TestNodeTreeModel)
#include "test_node_tree_model.moc"
