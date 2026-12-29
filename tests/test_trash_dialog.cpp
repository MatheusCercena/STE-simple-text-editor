#include "ui/TrashDialog.h"

#include <QColor>
#include <QLabel>
#include <QPalette>
#include <QPushButton>
#include <QSignalSpy>
#include <QTreeWidget>
#include <QtTest>

#include <optional>
#include <vector>

namespace {

ste::NodeMeta makeTrashedNode(ste::NodeId id, const QString& title, std::int64_t deletedAt) {
    ste::NodeMeta meta;
    meta.id = id;
    meta.title = title;
    meta.isDeleted = true;
    meta.deletedAt = deletedAt;
    return meta;
}

} // namespace

class TestTrashDialog : public QObject {
    Q_OBJECT

private slots:
    void initialEmptyStateAndDarkTheme();
    void populatesNodesAndUpdatesButtonStates();
    void restoreEmitsSignalWithoutConfirmation();
    void deletePermanentlyRespectsConfirmation();
    void emptyTrashRespectsConfirmation();
    void displaysErrorMessageAndClearsOnRefresh();
};

void TestTrashDialog::initialEmptyStateAndDarkTheme() {
    ste::TrashDialog dialog;

    QCOMPARE(dialog.palette().color(QPalette::Window), QColor(Qt::black));
    QCOMPARE(dialog.palette().color(QPalette::Base), QColor(Qt::black));
    QVERIFY(dialog.isModal());
    QCOMPARE(dialog.itemCount(), 0);
    QVERIFY(!dialog.selectedNodeId().has_value());

    auto* status = dialog.findChild<QLabel*>(QStringLiteral("trashStatusLabel"));
    auto* restoreBtn = dialog.findChild<QPushButton*>(QStringLiteral("restoreButton"));
    auto* deleteBtn = dialog.findChild<QPushButton*>(QStringLiteral("deletePermanentlyButton"));
    auto* emptyBtn = dialog.findChild<QPushButton*>(QStringLiteral("emptyTrashButton"));
    auto* closeBtn = dialog.findChild<QPushButton*>(QStringLiteral("closeButton"));

    QVERIFY(status != nullptr && status->text() == QStringLiteral("Trash is empty."));
    QVERIFY(restoreBtn != nullptr && !restoreBtn->isEnabled());
    QVERIFY(deleteBtn != nullptr && !deleteBtn->isEnabled());
    QVERIFY(emptyBtn != nullptr && !emptyBtn->isEnabled());
    QVERIFY(closeBtn != nullptr && closeBtn->isEnabled());
}

void TestTrashDialog::populatesNodesAndUpdatesButtonStates() {
    ste::TrashDialog dialog;
    dialog.setTrashNodes({
        makeTrashedNode(11, QStringLiteral("Old Draft"), 1700000000),
        makeTrashedNode(22, QStringLiteral("Scratchpad"), 0),
    });

    auto* list = dialog.findChild<QTreeWidget*>(QStringLiteral("trashListWidget"));
    auto* status = dialog.findChild<QLabel*>(QStringLiteral("trashStatusLabel"));
    auto* restoreBtn = dialog.findChild<QPushButton*>(QStringLiteral("restoreButton"));
    auto* deleteBtn = dialog.findChild<QPushButton*>(QStringLiteral("deletePermanentlyButton"));
    auto* emptyBtn = dialog.findChild<QPushButton*>(QStringLiteral("emptyTrashButton"));

    QVERIFY(list != nullptr);
    QCOMPARE(dialog.itemCount(), 2);
    QCOMPARE(list->topLevelItem(0)->text(0), QStringLiteral("Old Draft"));
    QVERIFY(!list->topLevelItem(0)->text(1).isEmpty());
    QVERIFY(list->topLevelItem(0)->text(1) != QStringLiteral("—"));
    QCOMPARE(list->topLevelItem(1)->text(0), QStringLiteral("Scratchpad"));
    QCOMPARE(list->topLevelItem(1)->text(1), QStringLiteral("—"));
    QCOMPARE(status->text(), QStringLiteral("2 items in trash."));

    // Items present, none selected: Empty Trash enabled; Restore/Delete disabled.
    QVERIFY(!restoreBtn->isEnabled());
    QVERIFY(!deleteBtn->isEnabled());
    QVERIFY(emptyBtn->isEnabled());

    // Select first item: all action buttons enabled.
    list->setCurrentItem(list->topLevelItem(0));
    QCOMPARE(dialog.selectedNodeId(), std::optional<ste::NodeId>{11});
    QVERIFY(restoreBtn->isEnabled());
    QVERIFY(deleteBtn->isEnabled());
    QVERIFY(emptyBtn->isEnabled());

    // Refresh keeping node 11 preserves selection; removing it clears selection.
    dialog.setTrashNodes({
        makeTrashedNode(11, QStringLiteral("Old Draft"), 1700000000),
    });
    QCOMPARE(status->text(), QStringLiteral("1 item in trash."));
    QCOMPARE(dialog.selectedNodeId(), std::optional<ste::NodeId>{11});

    dialog.setTrashNodes({});
    QCOMPARE(dialog.itemCount(), 0);
    QVERIFY(!dialog.selectedNodeId().has_value());
    QVERIFY(!restoreBtn->isEnabled());
    QVERIFY(!deleteBtn->isEnabled());
    QVERIFY(!emptyBtn->isEnabled());
}

void TestTrashDialog::restoreEmitsSignalWithoutConfirmation() {
    ste::TrashDialog dialog;
    dialog.setTrashNodes({makeTrashedNode(7, QStringLiteral("Restore Me"), 1700000000)});

    int confirmCalls = 0;
    dialog.setConfirmationCallback([&confirmCalls](const QString&, const QString&) {
        ++confirmCalls;
        return false;
    });

    auto* list = dialog.findChild<QTreeWidget*>(QStringLiteral("trashListWidget"));
    list->setCurrentItem(list->topLevelItem(0));

    QSignalSpy restoreSpy(&dialog, &ste::TrashDialog::restoreRequested);
    dialog.findChild<QPushButton*>(QStringLiteral("restoreButton"))->click();

    QCOMPARE(confirmCalls, 0);
    QCOMPARE(restoreSpy.count(), 1);
    QCOMPARE(restoreSpy.at(0).at(0).value<ste::NodeId>(), ste::NodeId{7});
}

void TestTrashDialog::deletePermanentlyRespectsConfirmation() {
    ste::TrashDialog dialog;
    dialog.setTrashNodes({makeTrashedNode(9, QStringLiteral("Gone Forever"), 1700000000)});

    auto* list = dialog.findChild<QTreeWidget*>(QStringLiteral("trashListWidget"));
    list->setCurrentItem(list->topLevelItem(0));

    QSignalSpy deleteSpy(&dialog, &ste::TrashDialog::deletePermanentlyRequested);
    auto* deleteBtn = dialog.findChild<QPushButton*>(QStringLiteral("deletePermanentlyButton"));

    int confirmCalls = 0;
    dialog.setConfirmationCallback([&confirmCalls](const QString&, const QString&) {
        ++confirmCalls;
        return false;
    });
    deleteBtn->click();
    QCOMPARE(confirmCalls, 1);
    QCOMPARE(deleteSpy.count(), 0);

    dialog.setConfirmationCallback([&confirmCalls](const QString&, const QString&) {
        ++confirmCalls;
        return true;
    });
    deleteBtn->click();
    QCOMPARE(confirmCalls, 2);
    QCOMPARE(deleteSpy.count(), 1);
    QCOMPARE(deleteSpy.at(0).at(0).value<ste::NodeId>(), ste::NodeId{9});
}

void TestTrashDialog::emptyTrashRespectsConfirmation() {
    ste::TrashDialog dialog;
    dialog.setTrashNodes({
        makeTrashedNode(1, QStringLiteral("One"), 1700000000),
        makeTrashedNode(2, QStringLiteral("Two"), 1700000001),
    });

    QSignalSpy emptySpy(&dialog, &ste::TrashDialog::emptyTrashRequested);
    auto* emptyBtn = dialog.findChild<QPushButton*>(QStringLiteral("emptyTrashButton"));

    int confirmCalls = 0;
    dialog.setConfirmationCallback([&confirmCalls](const QString&, const QString&) {
        ++confirmCalls;
        return false;
    });
    emptyBtn->click();
    QCOMPARE(confirmCalls, 1);
    QCOMPARE(emptySpy.count(), 0);

    dialog.setConfirmationCallback([&confirmCalls](const QString&, const QString&) {
        ++confirmCalls;
        return true;
    });
    emptyBtn->click();
    QCOMPARE(confirmCalls, 2);
    QCOMPARE(emptySpy.count(), 1);
}

void TestTrashDialog::displaysErrorMessageAndClearsOnRefresh() {
    ste::TrashDialog dialog;
    auto* errorLabel = dialog.findChild<QLabel*>(QStringLiteral("trashErrorLabel"));
    QVERIFY(errorLabel != nullptr);
    QVERIFY(errorLabel->isHidden());

    dialog.setErrorMessage(QStringLiteral("Failed to delete node."));
    QVERIFY(!errorLabel->isHidden());
    QCOMPARE(errorLabel->text(), QStringLiteral("Failed to delete node."));

    dialog.setTrashNodes({});
    QVERIFY(errorLabel->isHidden());
    QVERIFY(errorLabel->text().isEmpty());
}

QTEST_MAIN(TestTrashDialog)
#include "test_trash_dialog.moc"
