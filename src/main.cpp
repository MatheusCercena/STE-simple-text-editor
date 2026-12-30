#include "models/NodeTreeModel.h"
#include "persistence/DatabaseRepository.h"
#include "persistence/DatabaseWorker.h"
#include "persistence/SqliteConnection.h"
#include "ui/MainWindow.h"
#include "utils/SecureBuffer.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QItemSelectionModel>
#include <QMetaObject>
#include <QTemporaryDir>
#include <QThread>
#include <QTreeView>
#include <Qt>

#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#if defined(__GLIBC__)
#include <malloc.h>
#endif

namespace {

constexpr const char* kDemoPassphrase = "demo-session-pass";

std::shared_ptr<ste::SecureBuffer> makePassphrase(const char* text) {
    const std::string_view view(text);
    auto buf = std::make_shared<ste::SecureBuffer>(view.size());
    buf->assign(view);
    return buf;
}

void seedDemoDatabase(const QString& dbPath) {
    ste::SqliteConnection conn;
    auto pass = makePassphrase(kDemoPassphrase);
    if (!conn.open(dbPath, *pass).ok()) {
        return;
    }

    ste::DatabaseRepository repo(conn);
    if (!repo.initializeSchema().ok()) {
        conn.close();
        return;
    }

    if (const auto work = repo.createNode(std::nullopt, 0, QStringLiteral("Work")); work.ok()) {
        if (const auto specs = repo.createNode(*work.value, 0, QStringLiteral("Specs"));
            specs.ok()) {
            (void)repo.createNode(*specs.value, 0, QStringLiteral("Architecture"));
        }
        (void)repo.createNode(*work.value, 1, QStringLiteral("Meeting Notes"));
    }

    if (const auto personal = repo.createNode(std::nullopt, 1, QStringLiteral("Personal"));
        personal.ok()) {
        (void)repo.createNode(*personal.value, 0, QStringLiteral("Journal"));
        (void)repo.createNode(*personal.value, 1, QStringLiteral("Reading List"));
    }

    (void)repo.createNode(std::nullopt, 2, QStringLiteral("Ideas"));
    conn.close();
}

} // namespace

int main(int argc, char* argv[]) {
#if defined(__GLIBC__)
    // Pin glibc's mmap threshold at 128 KiB so large QImage/libwebp buffers are returned
    // immediately to the OS on free() instead of staying in per-thread heap arenas (NFR-12).
    mallopt(M_MMAP_THRESHOLD, 128 * 1024);
#endif

    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("simple-text-editor"));
    QCoreApplication::setApplicationName(QStringLiteral("simple-text-editor"));

    // Disable all Qt UI transition effects globally (NFR-04, ADR 0005).
    QApplication::setEffectEnabled(Qt::UI_AnimateMenu, false);
    QApplication::setEffectEnabled(Qt::UI_FadeMenu, false);
    QApplication::setEffectEnabled(Qt::UI_AnimateCombo, false);
    QApplication::setEffectEnabled(Qt::UI_AnimateTooltip, false);
    QApplication::setEffectEnabled(Qt::UI_FadeTooltip, false);
    QApplication::setEffectEnabled(Qt::UI_AnimateToolBox, false);

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("Ultra-lightweight encrypted hierarchical rich text editor"));
    parser.addHelpOption();
    const QCommandLineOption demoOption(
        QStringLiteral("demo"),
        QStringLiteral("Open an ephemeral encrypted database seeded with sample nodes."));
    parser.addOption(demoOption);
    parser.process(app);

    ste::MainWindow window;

    QTemporaryDir tempDir;
    QThread workerThread;
    ste::DatabaseWorker worker;
    worker.moveToThread(&workerThread);
    workerThread.start();
    window.bindDatabaseWorker(&worker);

    if (parser.isSet(demoOption) && tempDir.isValid()) {
        const QString dbPath = tempDir.filePath(QStringLiteral("demo-vault.db"));
        seedDemoDatabase(dbPath);

        QObject::connect(
            &worker, &ste::DatabaseWorker::databaseOpened, &window,
            [&window](bool ok, const QString&, std::vector<ste::NodeMeta> activeNodes) {
                if (!ok) {
                    return;
                }
                window.nodeTreeModel()->resetFromMetadata(std::move(activeNodes));
                window.expandAllNodes();
                const QModelIndex firstIdx = window.nodeTreeModel()->index(0, 0);
                if (firstIdx.isValid() && window.sidebarTreeView() != nullptr &&
                    window.sidebarTreeView()->selectionModel() != nullptr) {
                    window.sidebarTreeView()->selectionModel()->setCurrentIndex(
                        firstIdx, QItemSelectionModel::ClearAndSelect);
                }
            },
            Qt::QueuedConnection);

        auto openPass = makePassphrase(kDemoPassphrase);
        QMetaObject::invokeMethod(
            &worker, [&worker, dbPath, openPass]() { worker.openDatabase(dbPath, openPass, 30); },
            Qt::QueuedConnection);
    } else {
        window.setPersistLastDatabasePath(true);
        QMetaObject::invokeMethod(&window, &ste::MainWindow::initializeStartupVault,
                                  Qt::QueuedConnection);
    }

    window.show();
    const int exitCode = app.exec();

    window.bindDatabaseWorker(nullptr);
    QMetaObject::invokeMethod(
        &worker, [&worker]() { worker.closeDatabase(false, 0, QString{}); },
        Qt::BlockingQueuedConnection);
    workerThread.quit();
    workerThread.wait();

    return exitCode;
}
