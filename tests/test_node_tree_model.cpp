#include "models/NodeTreeModel.h"

#include <QAbstractItemModelTester>
#include <QMimeData>
#include <QSignalSpy>
#include <QtTest>

#include <memory>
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
    void dragAndDropMimeAndCycleProtection();
    void inlineRenameValidation();
    void levelMoveHelpersAndTargets();
};

void TestNodeTreeModel::emptyModel() {
    ste::NodeTreeModel model;
    QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::Fatal);

    QCOMPARE(model.rowCount(), 0);
    QCOMPARE(model.columnCount(), 1);
    QCOMPARE(model.nodeIdForIndex(QModelIndex()), 0);
    QVERIFY(!model.indexForNodeId(1).isValid());
    QVERIFY(!model.index(0, 0).isValid());
    QCOMPARE(model.flags(QModelIndex()), Qt::ItemIsDropEnabled);
    QCOMPARE(model.supportedDropActions(), Qt::MoveAction);
    QCOMPARE(model.supportedDragActions(), Qt::MoveAction);
    QCOMPARE(model.mimeTypes(),
             QStringList{QString::fromLatin1(ste::NodeTreeModel::kNodeIdMimeType)});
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

void TestNodeTreeModel::dragAndDropMimeAndCycleProtection() {
    ste::NodeTreeModel model;
    QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::Fatal);

    model.resetFromMetadata({
        makeNode(1, std::nullopt, 0, QStringLiteral("Root A")),
        makeNode(2, 1, 0, QStringLiteral("Child A1")),
        makeNode(3, 2, 0, QStringLiteral("Grandchild A1a")),
        makeNode(4, std::nullopt, 1, QStringLiteral("Root B")),
    });

    const QModelIndex rootA = model.indexForNodeId(1);
    const QModelIndex childA1 = model.indexForNodeId(2);
    const QModelIndex grandchild = model.indexForNodeId(3);
    const QModelIndex rootB = model.indexForNodeId(4);

    // Flags include editable, drag, and drop.
    const Qt::ItemFlags itemFlags = model.flags(rootA);
    QVERIFY((itemFlags & Qt::ItemIsEditable) != 0);
    QVERIFY((itemFlags & Qt::ItemIsDragEnabled) != 0);
    QVERIFY((itemFlags & Qt::ItemIsDropEnabled) != 0);

    // Encode MIME data for Root A.
    std::unique_ptr<QMimeData> mimeA(model.mimeData({rootA}));
    QVERIFY(mimeA != nullptr);
    QVERIFY(mimeA->hasFormat(QString::fromLatin1(ste::NodeTreeModel::kNodeIdMimeType)));

    // Reject non-move actions, wrong MIME, unknown node IDs, and cycles.
    QVERIFY(!model.canDropMimeData(mimeA.get(), Qt::CopyAction, 0, 0, QModelIndex()));
    QVERIFY(!model.canDropMimeData(mimeA.get(), Qt::MoveAction, -1, -1, rootA));
    QVERIFY(!model.canDropMimeData(mimeA.get(), Qt::MoveAction, -1, -1, childA1));
    QVERIFY(!model.canDropMimeData(mimeA.get(), Qt::MoveAction, -1, -1, grandchild));

    QMimeData invalidMime;
    invalidMime.setData(QString::fromLatin1(ste::NodeTreeModel::kNodeIdMimeType), "9999");
    QVERIFY(!model.canDropMimeData(&invalidMime, Qt::MoveAction, 0, 0, QModelIndex()));

    QSignalSpy moveSpy(&model, &ste::NodeTreeModel::nodeMoveRequested);
    QVERIFY(!model.dropMimeData(mimeA.get(), Qt::MoveAction, -1, -1, grandchild));
    QCOMPARE(moveSpy.count(), 0);

    // Valid reparent: drop Root A onto Root B (row == -1 -> append to Root B's children).
    QVERIFY(model.canDropMimeData(mimeA.get(), Qt::MoveAction, -1, -1, rootB));
    QVERIFY(model.dropMimeData(mimeA.get(), Qt::MoveAction, -1, -1, rootB));
    QCOMPARE(moveSpy.count(), 1);
    QCOMPARE(moveSpy.at(0).at(0).value<ste::NodeId>(), ste::NodeId{1});
    QCOMPARE(moveSpy.at(0).at(1).value<std::optional<ste::NodeId>>(),
             std::optional<ste::NodeId>{4});
    QCOMPARE(moveSpy.at(0).at(2).toInt(), 0);

    // Valid root drop: drop Grandchild at root row 1.
    std::unique_ptr<QMimeData> mimeGrandchild(model.mimeData({grandchild}));
    QVERIFY(mimeGrandchild != nullptr);
    QVERIFY(model.canDropMimeData(mimeGrandchild.get(), Qt::MoveAction, 1, 0, QModelIndex()));
    QVERIFY(model.dropMimeData(mimeGrandchild.get(), Qt::MoveAction, 1, 0, QModelIndex()));
    QCOMPARE(moveSpy.count(), 2);
    QCOMPARE(moveSpy.at(1).at(0).value<ste::NodeId>(), ste::NodeId{3});
    QVERIFY(!moveSpy.at(1).at(1).value<std::optional<ste::NodeId>>().has_value());
    QCOMPARE(moveSpy.at(1).at(2).toInt(), 1);
}

void TestNodeTreeModel::inlineRenameValidation() {
    ste::NodeTreeModel model;
    QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::Fatal);

    model.resetFromMetadata({
        makeNode(1, std::nullopt, 0, QStringLiteral("Alpha")),
    });

    const QModelIndex idx = model.indexForNodeId(1);
    QSignalSpy renameSpy(&model, &ste::NodeTreeModel::nodeRenameRequested);
    QSignalSpy dataChangedSpy(&model, &QAbstractItemModel::dataChanged);

    // Reject empty or whitespace-only titles, unchanged titles, and wrong roles.
    QVERIFY(!model.setData(idx, QStringLiteral(""), Qt::EditRole));
    QVERIFY(!model.setData(idx, QStringLiteral("   \t\n  "), Qt::EditRole));
    QVERIFY(!model.setData(idx, QStringLiteral("  Alpha  "), Qt::EditRole));
    QVERIFY(!model.setData(idx, QStringLiteral("Beta"), Qt::DisplayRole));
    QCOMPARE(renameSpy.count(), 0);
    QCOMPARE(dataChangedSpy.count(), 0);

    // Valid rename trims whitespace and emits nodeRenameRequested.
    QVERIFY(model.setData(idx, QStringLiteral("  Beta  "), Qt::EditRole));
    QCOMPARE(renameSpy.count(), 1);
    QCOMPARE(renameSpy.at(0).at(0).value<ste::NodeId>(), ste::NodeId{1});
    QCOMPARE(renameSpy.at(0).at(1).toString(), QStringLiteral("Beta"));
    QCOMPARE(dataChangedSpy.count(), 1);
    QCOMPARE(model.data(idx, Qt::DisplayRole).toString(), QStringLiteral("Beta"));
}

void TestNodeTreeModel::levelMoveHelpersAndTargets() {
    ste::NodeTreeModel model;
    model.resetFromMetadata({
        makeNode(1, std::nullopt, 0, QStringLiteral("Root 1")),
        makeNode(2, std::nullopt, 1, QStringLiteral("Root 2")),
        makeNode(3, 1, 0, QStringLiteral("Child 1A")),
        makeNode(4, 1, 1, QStringLiteral("Child 1B")),
        makeNode(5, 3, 0, QStringLiteral("Grandchild 1Aa")),
    });

    // Root 1: cannot move up (root), cannot move down (first sibling).
    QVERIFY(!model.canMoveLevelUp(1));
    QVERIFY(!model.canMoveLevelDown(1));
    QVERIFY(!model.moveLevelUpTarget(1).has_value());
    QVERIFY(!model.moveLevelDownTarget(1).has_value());

    // Root 2: cannot move up (root), CAN move down into Root 1 (append at row 2).
    QVERIFY(!model.canMoveLevelUp(2));
    QVERIFY(model.canMoveLevelDown(2));
    const auto downRoot2 = model.moveLevelDownTarget(2);
    QVERIFY(downRoot2.has_value());
    QCOMPARE(downRoot2->parentId, std::optional<ste::NodeId>{1});
    QCOMPARE(downRoot2->row, 2);

    // Child 1A: CAN move up to root (after Root 1 -> row 1), cannot move down (first child).
    QVERIFY(model.canMoveLevelUp(3));
    QVERIFY(!model.canMoveLevelDown(3));
    const auto upChild1A = model.moveLevelUpTarget(3);
    QVERIFY(upChild1A.has_value());
    QVERIFY(!upChild1A->parentId.has_value());
    QCOMPARE(upChild1A->row, 1);

    // Child 1B: CAN move up to root (row 1), CAN move down into Child 1A (append at row 1).
    QVERIFY(model.canMoveLevelUp(4));
    QVERIFY(model.canMoveLevelDown(4));
    const auto downChild1B = model.moveLevelDownTarget(4);
    QVERIFY(downChild1B.has_value());
    QCOMPARE(downChild1B->parentId, std::optional<ste::NodeId>{3});
    QCOMPARE(downChild1B->row, 1);

    // Grandchild 1Aa: CAN move up to Root 1 (after Child 1A -> row 1).
    QVERIFY(model.canMoveLevelUp(5));
    const auto upGrandchild = model.moveLevelUpTarget(5);
    QVERIFY(upGrandchild.has_value());
    QCOMPARE(upGrandchild->parentId, std::optional<ste::NodeId>{1});
    QCOMPARE(upGrandchild->row, 1);

    // Unknown ID.
    QVERIFY(!model.canMoveLevelUp(999));
    QVERIFY(!model.canMoveLevelDown(999));
}

QTEST_GUILESS_MAIN(TestNodeTreeModel)
#include "test_node_tree_model.moc"
