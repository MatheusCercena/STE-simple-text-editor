#include "app/AppConfig.h"
#include "app/AppPaths.h"
#include "models/NodeTreeModel.h"
#include "persistence/DatabaseRepository.h"
#include "persistence/DatabaseWorker.h"
#include "persistence/SqliteConnection.h"
#include "ui/MainWindow.h"
#include "ui/WindowAppearance.h"
#include "utils/MemoryTuning.h"
#include "utils/SecureBuffer.h"

#include <QApplication>
#include <QColor>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QItemSelectionModel>
#include <QMetaObject>
#include <QPalette>
#include <QPixmapCache>
#include <QTemporaryDir>
#include <QThread>
#include <QTreeView>
#include <Qt>
#include <QtGlobal>

#include <memory>
#include <optional>
#include <string_view>
#include <vector>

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
    ste::configureProcessAllocator();

    // Force Qt's lightweight CPU-first Fusion style before QApplication initializes so desktop
    // theme plugins (e.g., KDE breeze6.so + KF6ConfigCore + per-widget QPropertyAnimation) are
    // never loaded (NFR-04, FR-04).
    QApplication::setStyle(QStringLiteral("Fusion"));

    QApplication app(argc, argv);
#if !defined(Q_OS_WIN)
    QCoreApplication::setOrganizationName(QStringLiteral("simple-text-editor"));
#endif
    QCoreApplication::setApplicationName(QStringLiteral("simple-text-editor"));
    ste::installDarkTitleBarFilter(app);

    // Cap Qt's global internal QPixmapCache at 2 MiB (default 10 MiB); note images reside in
    // NoteDocument::m_decodedImages (QImage), not in QPixmapCache.
    QPixmapCache::setCacheLimit(2048);

    // Apply pure-black dark palette globally so Fusion menus/dialogs stay consistent with FR-04.
    QPalette appPalette;
    appPalette.setColor(QPalette::Window, QColor(Qt::black));
    appPalette.setColor(QPalette::WindowText, QColor(Qt::white));
    appPalette.setColor(QPalette::Base, QColor(Qt::black));
    appPalette.setColor(QPalette::AlternateBase, QColor(0x0D, 0x0D, 0x0D));
    appPalette.setColor(QPalette::ToolTipBase, QColor(0x14, 0x14, 0x14));
    appPalette.setColor(QPalette::ToolTipText, QColor(Qt::white));
    appPalette.setColor(QPalette::Text, QColor(Qt::white));
    appPalette.setColor(QPalette::Button, QColor(0x0D, 0x0D, 0x0D));
    appPalette.setColor(QPalette::ButtonText, QColor(Qt::white));
    appPalette.setColor(QPalette::BrightText, QColor(Qt::white));
    appPalette.setColor(QPalette::Link, QColor(0x6E, 0xB5, 0xFF));
    appPalette.setColor(QPalette::Highlight, QColor(0x48, 0x48, 0x48));
    appPalette.setColor(QPalette::HighlightedText, QColor(Qt::white));
    appPalette.setColor(QPalette::Disabled, QPalette::Text, QColor(0x66, 0x66, 0x66));
    appPalette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(0x66, 0x66, 0x66));
    appPalette.setColor(QPalette::Disabled, QPalette::WindowText, QColor(0x66, 0x66, 0x66));
    app.setPalette(appPalette);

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

    const bool isDemoMode = parser.isSet(demoOption);
    const ste::AppPaths appPaths = ste::AppPaths::resolve();
    const ste::Result<bool> dirsResult = appPaths.ensureUserDirs();
    if (!dirsResult.ok()) {
        qWarning("Failed to prepare user directories: %s", qPrintable(dirsResult.error));
    }
    ste::AppConfig appConfig(appPaths);

    ste::MainWindow window(appPaths, &appConfig);

    QTemporaryDir tempDir;
    QThread workerThread;
    if constexpr (!ste::isAddressSanitizerBuild()) {
        workerThread.setStackSize(1024U * 1024U);
    }
    ste::DatabaseWorker worker;
    worker.moveToThread(&workerThread);
    workerThread.start();
    window.bindDatabaseWorker(&worker);

    if (isDemoMode && tempDir.isValid()) {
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
    const bool createBackupOnClose = !isDemoMode && dirsResult.ok() &&
                                     !appPaths.backupsDir().isEmpty() && window.maxBackups() > 0;
    const int maxBackupsOnClose = window.maxBackups();
    const QString backupsDirOnClose = createBackupOnClose ? appPaths.backupsDir() : QString{};
    QMetaObject::invokeMethod(
        &worker,
        [&worker, createBackupOnClose, maxBackupsOnClose, backupsDirOnClose]() {
            worker.closeDatabase(createBackupOnClose, maxBackupsOnClose, backupsDirOnClose);
        },
        Qt::BlockingQueuedConnection);
    if (!isDemoMode) {
        (void)appConfig.sync();
    }
    workerThread.quit();
    workerThread.wait();

    return exitCode;
}
