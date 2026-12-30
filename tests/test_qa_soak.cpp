#include "app/SessionController.h"
#include "models/HeadingIndex.h"
#include "models/NodeTreeModel.h"
#include "persistence/DatabaseWorker.h"
#include "services/NoteCache.h"
#include "services/SpellChecker.h"
#include "ui/MainToolbar.h"
#include "ui/MainWindow.h"
#include "ui/NoteDocument.h"
#include "ui/NoteEditor.h"
#include "ui/PasswordDialog.h"
#include "utils/SecureBuffer.h"
#include "utils/Types.h"

#include <QAction>
#include <QApplication>
#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QListWidget>
#include <QMetaObject>
#include <QPainter>
#include <QPoint>
#include <QRect>
#include <QRectF>
#include <QScrollBar>
#include <QSet>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextImageFormat>
#include <QThread>
#include <QThreadPool>
#include <QToolButton>
#include <QWindowStateChangeEvent>
#include <QtTest>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <random>
#include <string_view>
#include <unordered_set>
#include <vector>

#if defined(__GLIBC__)
#include <malloc.h>
#endif

namespace {

#if defined(__SANITIZE_ADDRESS__)
constexpr bool kRunningUnderAsan = true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
constexpr bool kRunningUnderAsan = true;
#else
constexpr bool kRunningUnderAsan = false;
#endif
#else
constexpr bool kRunningUnderAsan = false;
#endif

constexpr std::uint32_t kDefaultSeed = 42U;
constexpr int kDefaultIterations = 60;
constexpr int kWarmupPasses = 3;
constexpr int kMinActiveNodes = 18;
constexpr int kMaxActiveNodes = 26;
constexpr std::int64_t kMaxPlateauDriftKb = 3072;    // 3 MB net drift cap (baseline -> final).
constexpr std::int64_t kMaxSecondHalfDriftKb = 1536; // 1.5 MB cap (midpoint -> final).
constexpr int kMaxQObjectDrift = 25;

std::shared_ptr<ste::SecureBuffer> makePassphrase(const char* text) {
    const std::string_view view(text);
    auto buf = std::make_shared<ste::SecureBuffer>(view.size());
    buf->assign(view);
    return buf;
}

std::uint32_t readSeedFromEnv() {
    const QByteArray raw = qgetenv("STE_SOAK_SEED");
    if (raw.isEmpty()) {
        return kDefaultSeed;
    }
    bool ok = false;
    const unsigned long parsed = raw.toULong(&ok);
    return ok ? static_cast<std::uint32_t>(parsed) : kDefaultSeed;
}

int readIterationsFromEnv() {
    const QByteArray raw = qgetenv("STE_SOAK_ITERATIONS");
    if (raw.isEmpty()) {
        return kDefaultIterations;
    }
    bool ok = false;
    const int parsed = raw.toInt(&ok);
    return (ok && parsed >= 10) ? parsed : kDefaultIterations;
}

struct MemorySnapshot {
    int checkpoint = 0;
    std::int64_t vmRssKb = -1;
    std::int64_t vmHwmKb = -1;
    std::int64_t privateDirtyKb = -1;
    int openFds = -1;
    int threadCount = -1;
    int mainWindowQObjects = 0;
    int noteEditorQObjects = 0;
};

bool isRunningUnderHeaptrack() {
    if (qgetenv("LD_PRELOAD").contains("heaptrack")) {
        return true;
    }
    QFile maps(QStringLiteral("/proc/self/maps"));
    if (maps.open(QIODevice::ReadOnly)) {
        return maps.readAll().contains("libheaptrack");
    }
    return false;
}

std::int64_t parseProcIntField(const QString& path, const QByteArray& prefix) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return -1;
    }
    const QByteArray content = file.readAll();
    const QList<QByteArray> lines = content.split('\n');
    for (const QByteArray& line : lines) {
        if (!line.startsWith(prefix)) {
            continue;
        }
        const QByteArray rest = line.mid(prefix.size()).simplified();
        const QList<QByteArray> parts = rest.split(' ');
        for (const QByteArray& part : parts) {
            bool ok = false;
            const std::int64_t value = part.toLongLong(&ok);
            if (ok) {
                return value;
            }
        }
    }
    return -1;
}

int countOpenFileDescriptors() {
    const QDir fdDir(QStringLiteral("/proc/self/fd"));
    if (!fdDir.exists()) {
        return -1;
    }
    return static_cast<int>(fdDir.entryList(QDir::NoDotAndDotDot | QDir::AllEntries).size());
}

// Captures raw process metrics without invoking malloc_trim (avoids observer effect during soak).
MemorySnapshot captureMetrics(int checkpoint, const ste::MainWindow& window) {
    MemorySnapshot snap;
    snap.checkpoint = checkpoint;
    snap.vmRssKb = parseProcIntField(QStringLiteral("/proc/self/status"), "VmRSS:");
    snap.vmHwmKb = parseProcIntField(QStringLiteral("/proc/self/status"), "VmHWM:");
    snap.privateDirtyKb =
        parseProcIntField(QStringLiteral("/proc/self/smaps_rollup"), "Private_Dirty:");
    snap.openFds = countOpenFileDescriptors();
    snap.threadCount =
        static_cast<int>(parseProcIntField(QStringLiteral("/proc/self/status"), "Threads:"));
    snap.mainWindowQObjects = static_cast<int>(window.findChildren<QObject*>().size());
    snap.noteEditorQObjects =
        static_cast<int>(window.noteEditor()->findChildren<QObject*>().size());
    return snap;
}

void logMemorySnapshot(const char* phase, const MemorySnapshot& snap) {
    qInfo().noquote() << QStringLiteral("[SOAK %1 #%2] VmRSS=%3 kB | VmHWM=%4 kB | "
                                        "Private_Dirty=%5 kB | FDs=%6 | Threads=%7 | "
                                        "QObjects(MainWindow=%8, Editor=%9)")
                             .arg(QString::fromLatin1(phase))
                             .arg(snap.checkpoint)
                             .arg(snap.vmRssKb)
                             .arg(snap.vmHwmKb)
                             .arg(snap.privateDirtyKb)
                             .arg(snap.openFds)
                             .arg(snap.threadCount)
                             .arg(snap.mainWindowQObjects)
                             .arg(snap.noteEditorQObjects);
}

struct SyntheticDictionary {
    QTemporaryDir dir;
    QString affPath;
    QString dicPath;

    bool create() {
        if (!dir.isValid()) {
            return false;
        }
        affPath = dir.filePath(QStringLiteral("en_US.aff"));
        dicPath = dir.filePath(QStringLiteral("en_US.dic"));

        QFile affFile(affPath);
        if (!affFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return false;
        }
        affFile.write("SET UTF-8\nTRY esianrtolcdugmphbyfvkwz\n");
        affFile.close();

        QFile dicFile(dicPath);
        if (!dicFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return false;
        }
        dicFile.write("12\n"
                      "hello\n"
                      "world\n"
                      "editor\n"
                      "spelling\n"
                      "encrypted\n"
                      "document\n"
                      "notebook\n"
                      "heading\n"
                      "iteration\n"
                      "summary\n"
                      "offline\n"
                      "testing\n");
        dicFile.close();
        return true;
    }
};

QImage makeSmallTransparentImage(std::mt19937& rng) {
    QImage img(240, 160, QImage::Format_ARGB32);
    img.fill(Qt::transparent);
    QPainter p(&img);
    std::uniform_int_distribution<int> colorDist(20, 220);
    std::uniform_int_distribution<int> posDist(10, 100);
    p.setPen(QPen(QColor(colorDist(rng), colorDist(rng), colorDist(rng), 255), 3));
    p.drawRect(posDist(rng) / 2, posDist(rng) / 2, 120, 70);
    p.setBrush(QColor(30, 30, 45, 220));
    p.drawEllipse(60, 40, 80, 60);
    p.end();
    return img;
}

QImage makeLargeColorImage(std::mt19937& rng) {
    QImage img(1920, 1080, QImage::Format_RGB32);
    std::uniform_int_distribution<int> baseDist(30, 180);
    const int baseR = baseDist(rng);
    const int baseG = baseDist(rng);
    const int baseB = baseDist(rng);

    for (int y = 0; y < img.height(); ++y) {
        auto* row = reinterpret_cast<QRgb*>(img.scanLine(y));
        const int g = (baseG + (y * 120) / img.height()) & 0xFF;
        for (int x = 0; x < img.width(); ++x) {
            const int r = (baseR + (x * 120) / img.width()) & 0xFF;
            const int b = (baseB + ((x ^ y) & 0x3F)) & 0xFF;
            row[x] = qRgb(r, g, b);
        }
    }

    QPainter p(&img);
    p.setPen(QPen(Qt::white, 6));
    p.drawRect(80, 80, 600, 400);
    p.setPen(QPen(QColor(255, 210, 60), 4));
    p.drawLine(100, 900, 1800, 150);
    p.end();
    return img;
}

struct SoakHarness {
    QThread workerThread;
    ste::DatabaseWorker worker;
    ste::MainWindow window;

    std::vector<ste::NodeMeta> activeNodes;
    std::vector<ste::NodeMeta> trashNodes;
    int pendingImageInserts = 0;
    QSet<ste::ImageId> pendingImageDecodes;
    int operationFailures = 0;
    int dbErrorCount = 0;
    int noteLoadFailures = 0;
    int saveFailures = 0;
    int imageInsertFailures = 0;
    int imageLoadFailures = 0;
    QString lastFailureDetail;
    int nodeTitleCounter = 1;
    bool usingSystemDictionary = false;
    SyntheticDictionary syntheticDict;
    ste::NodeId pinnedRootNodeId = 0;
    ste::NodeId pinnedMediaNodeId = 0;

    SoakHarness() {
        worker.moveToThread(&workerThread);
        workerThread.start();
        window.bindDatabaseWorker(&worker);
        window.resize(1280, 800);
        window.setSpellMinimizeUnloadDelayMs(20);
        window.setConfirmationCallback([](const QString&, const QString&, bool) { return true; });
        window.setMissingDictionaryCallback([]() {});
        window.show();
        QCoreApplication::processEvents();

        QObject::connect(
            &worker, &ste::DatabaseWorker::treeNodesUpdated, &window,
            [this](std::vector<ste::NodeMeta> nodes, std::optional<ste::NodeId>) {
                activeNodes = std::move(nodes);
            },
            Qt::QueuedConnection);

        QObject::connect(
            &worker, &ste::DatabaseWorker::trashNodesLoaded, &window,
            [this](std::vector<ste::NodeMeta> nodes) { trashNodes = std::move(nodes); },
            Qt::QueuedConnection);

        QObject::connect(
            &worker, &ste::DatabaseWorker::operationFailed, &window,
            [this](const QString& op, const QString& err) {
                ++operationFailures;
                lastFailureDetail = QStringLiteral("operationFailed(%1): %2").arg(op, err);
            },
            Qt::QueuedConnection);

        QObject::connect(&window, &ste::MainWindow::databaseErrorOccurred, &window,
                         [this](const QString& op, const QString& err) {
                             ++dbErrorCount;
                             lastFailureDetail =
                                 QStringLiteral("databaseError(%1): %2").arg(op, err);
                         });

        ste::SessionController* session = window.sessionController();
        QObject::connect(session, &ste::SessionController::noteLoadFailed, &window,
                         [this](ste::NodeId id, const QString& err) {
                             ++noteLoadFailures;
                             lastFailureDetail =
                                 QStringLiteral("noteLoadFailed(%1): %2").arg(id).arg(err);
                         });
        QObject::connect(session, &ste::SessionController::saveFailed, &window,
                         [this](ste::NodeId id, const QString& err) {
                             ++saveFailures;
                             lastFailureDetail =
                                 QStringLiteral("saveFailed(%1): %2").arg(id).arg(err);
                         });
        QObject::connect(session, &ste::SessionController::imageReady, &window,
                         [this](ste::NodeId, int, ste::ImageId, int, int) {
                             if (pendingImageInserts > 0) {
                                 --pendingImageInserts;
                             }
                         });
        QObject::connect(
            session, &ste::SessionController::imageInsertFailed, &window,
            [this](ste::NodeId id, int token, const QString& err) {
                if (pendingImageInserts > 0) {
                    --pendingImageInserts;
                }
                ++imageInsertFailures;
                lastFailureDetail =
                    QStringLiteral("imageInsertFailed(%1,%2): %3").arg(id).arg(token).arg(err);
            });
        QObject::connect(window.noteEditor(), &ste::NoteEditor::imageLoadRequested, &window,
                         [this](ste::ImageId id) { pendingImageDecodes.insert(id); });
        QObject::connect(
            session, &ste::SessionController::imageDecoded, &window,
            [this](ste::ImageId id, const QImage&) { pendingImageDecodes.remove(id); });
        QObject::connect(session, &ste::SessionController::imageLoadFailed, &window,
                         [this](ste::ImageId id, const QString& err) {
                             pendingImageDecodes.remove(id);
                             ++imageLoadFailures;
                             lastFailureDetail =
                                 QStringLiteral("imageLoadFailed(%1): %2").arg(id).arg(err);
                         });
        QObject::connect(session, &ste::SessionController::imageLoadsReset, &window,
                         [this]() { pendingImageDecodes.clear(); });
    }

    ~SoakHarness() {
        window.bindDatabaseWorker(nullptr);
        QMetaObject::invokeMethod(
            &worker, [this]() { worker.closeDatabase(false, 0, QString{}); },
            Qt::BlockingQueuedConnection);
        workerThread.quit();
        workerThread.wait();
    }

    bool hasAnyError() const noexcept {
        return operationFailures > 0 || dbErrorCount > 0 || noteLoadFailures > 0 ||
               saveFailures > 0 || imageInsertFailures > 0 || imageLoadFailures > 0;
    }

    void flushWorkerBarrier() {
        QMetaObject::invokeMethod(&worker, []() {}, Qt::BlockingQueuedConnection);
    }

    bool drainAllAsync(int timeoutMs = 15'000) {
        QElapsedTimer timer;
        timer.start();
        ste::SessionController* session = window.sessionController();
        ste::SpellChecker* checker = window.noteEditor()->spellChecker();

        for (int settleRound = 0; settleRound < 3; ++settleRound) {
            while (timer.elapsed() < timeoutMs) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
                QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
                QThreadPool::globalInstance()->waitForDone(50);
                flushWorkerBarrier();
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
                QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

                const bool workerBusy = session->isSaveInFlight() || pendingImageInserts > 0 ||
                                        !pendingImageDecodes.isEmpty() ||
                                        checker->isAsyncLoadInFlight();
                if (!workerBusy) {
                    break;
                }
                QTest::qWait(10);
            }
            if (timer.elapsed() >= timeoutMs) {
                return false;
            }
        }
        return true;
    }

    bool openEncryptedVault(const QString& vaultPath, const char* passphrase) {
        QSignalSpy vaultSpy(&window, &ste::MainWindow::vaultOpened);
        QSignalSpy dbOpenedSpy(&worker, &ste::DatabaseWorker::databaseOpened);

        window.setEncryptionChoiceCallback([](const QString&, const QString&) {
            return ste::MainWindow::EncryptionChoice::WithPassword;
        });
        window.setVaultLocationChoiceCallback([](const QString&, const QString&) {
            return ste::MainWindow::VaultLocationChoice::CustomFolder;
        });
        window.setSaveFileCallback(
            [&vaultPath](const QString&, const QString&, const QString&) { return vaultPath; });
        window.setPasswordCallback(
            [passphrase](ste::PasswordDialog::Mode, const QString&, const QString&) {
                return makePassphrase(passphrase);
            });

        window.mainToolbar()->newFileAction()->trigger();
        if (!QTest::qWaitFor([&]() { return vaultSpy.count() >= 1 && dbOpenedSpy.count() >= 1; },
                             10'000)) {
            return false;
        }
        if (!vaultSpy.at(0).at(0).toBool()) {
            return false;
        }
        activeNodes = dbOpenedSpy.at(0).at(2).value<std::vector<ste::NodeMeta>>();
        return drainAllAsync();
    }

    bool configureSpellDictionary() {
        ste::SpellChecker* checker = window.noteEditor()->spellChecker();
        checker->setIdleUnloadIntervalMs(0);

        const std::vector<ste::DictionaryInfo> systemDicts =
            ste::SpellChecker::discoverSystemDictionaries();
        if (!systemDicts.empty()) {
            const ste::DictionaryInfo* chosen = &systemDicts.front();
            for (const ste::DictionaryInfo& info : systemDicts) {
                if (info.locale.startsWith(QStringLiteral("en_US"), Qt::CaseInsensitive) ||
                    info.locale.startsWith(QStringLiteral("en_GB"), Qt::CaseInsensitive)) {
                    chosen = &info;
                    break;
                }
            }
            if (checker->loadDictionary(chosen->affPath, chosen->dicPath)) {
                usingSystemDictionary = true;
                checker->unloadDictionary();
                qInfo().noquote() << QStringLiteral(
                                         "[SOAK] Using system Hunspell dictionary: %1 (%2)")
                                         .arg(chosen->locale, chosen->dicPath);
                return true;
            }
        }

        if (!syntheticDict.create()) {
            return false;
        }
        if (!checker->loadDictionary(syntheticDict.affPath, syntheticDict.dicPath)) {
            return false;
        }
        usingSystemDictionary = false;
        checker->unloadDictionary();
        qInfo().noquote() << QStringLiteral(
            "[SOAK] No system Hunspell dictionary found; using synthetic en_US");
        return true;
    }

    bool selectNodeAndWait(ste::NodeId targetId) {
        ste::SessionController* session = window.sessionController();
        if (session->activeNodeId() == targetId) {
            return drainAllAsync();
        }
        QSignalSpy readySpy(session, &ste::SessionController::noteContentReady);
        session->selectNode(targetId);
        if (!QTest::qWaitFor([&]() { return readySpy.count() >= 1; }, 5000)) {
            return false;
        }
        return drainAllAsync();
    }

    std::vector<ste::NodeId> findLeafNodeIds(std::optional<ste::NodeId> excludeId) const {
        std::unordered_set<ste::NodeId> parentIds;
        for (const ste::NodeMeta& node : activeNodes) {
            if (node.parentId.has_value()) {
                parentIds.insert(*node.parentId);
            }
        }
        std::vector<ste::NodeId> leaves;
        for (const ste::NodeMeta& node : activeNodes) {
            if ((excludeId.has_value() && node.id == *excludeId) || node.id == pinnedRootNodeId ||
                node.id == pinnedMediaNodeId) {
                continue;
            }
            if (parentIds.find(node.id) == parentIds.end()) {
                leaves.push_back(node.id);
            }
        }
        return leaves;
    }

    bool seedInitialTree() {
        if (activeNodes.empty()) {
            return false;
        }
        const ste::NodeId rootId = activeNodes.front().id;
        pinnedRootNodeId = rootId;
        while (static_cast<int>(activeNodes.size()) < kMinActiveNodes) {
            const int idx = static_cast<int>(activeNodes.size());
            const std::optional<ste::NodeId> parentId =
                (idx % 3 == 0) ? std::nullopt : std::optional<ste::NodeId>(rootId);
            const QString title = QStringLiteral("Soak Node %1").arg(nodeTitleCounter++);
            QSignalSpy treeSpy(&worker, &ste::DatabaseWorker::treeNodesUpdated);
            QMetaObject::invokeMethod(
                &worker,
                [this, parentId, idx, title]() { worker.createNode(parentId, idx, title); },
                Qt::QueuedConnection);
            if (!QTest::qWaitFor([&]() { return treeSpy.count() >= 1; }, 5000)) {
                return false;
            }
            if (!drainAllAsync()) {
                return false;
            }
        }

        if (activeNodes.size() >= 2) {
            pinnedMediaNodeId = activeNodes[1].id;
        }

        // Populate a subset of nodes with baseline searchable content (including accented terms).
        for (std::size_t i = 0; i < std::min<std::size_t>(activeNodes.size(), 6); ++i) {
            if (!selectNodeAndWait(activeNodes[i].id)) {
                return false;
            }
            ste::NoteEditor* editor = window.noteEditor();
            editor->setPlainText(
                QStringLiteral("Overview Heading %1\n"
                               "Encrypted offline notebook with café, résumé, and ação terms.\n"
                               "Sample hello world document ready for soak testing.\n")
                    .arg(i + 1));
            QTextCursor c = editor->textCursor();
            c.movePosition(QTextCursor::Start);
            editor->setTextCursor(c);
            editor->applyHeadingLevel(1);
            window.sessionController()->flushNow();
            if (!drainAllAsync()) {
                return false;
            }
        }
        return true;
    }

    bool runTreeCrudAction(std::mt19937& rng, int forcedSubAction = -1) {
        if (activeNodes.empty()) {
            return false;
        }
        const auto pickNode = [&]() -> const ste::NodeMeta& {
            std::uniform_int_distribution<std::size_t> dist(0, activeNodes.size() - 1);
            return activeNodes[dist(rng)];
        };

        const int subAction = (forcedSubAction >= 0)
                                  ? forcedSubAction
                                  : std::uniform_int_distribution<int>(0, 5)(rng);

        switch (subAction) {
        case 0: { // Create sibling
            const ste::NodeMeta ref = pickNode();
            const QString title = QStringLiteral("Sibling %1").arg(nodeTitleCounter++);
            QSignalSpy treeSpy(&worker, &ste::DatabaseWorker::treeNodesUpdated);
            QMetaObject::invokeMethod(
                &worker,
                [this, ref, title]() { worker.createNode(ref.parentId, ref.sortOrder + 1, title); },
                Qt::QueuedConnection);
            if (!QTest::qWaitFor([&]() { return treeSpy.count() >= 1; }, 5000)) {
                return false;
            }
            break;
        }
        case 1: { // Create child
            const ste::NodeMeta parent = pickNode();
            const QString title = QStringLiteral("Child %1").arg(nodeTitleCounter++);
            QSignalSpy treeSpy(&worker, &ste::DatabaseWorker::treeNodesUpdated);
            QMetaObject::invokeMethod(
                &worker,
                [this, parentId = parent.id, title]() { worker.createNode(parentId, 0, title); },
                Qt::QueuedConnection);
            if (!QTest::qWaitFor([&]() { return treeSpy.count() >= 1; }, 5000)) {
                return false;
            }
            break;
        }
        case 2: { // Rename
            const ste::NodeMeta target = pickNode();
            const QString newTitle = QStringLiteral("Renamed %1").arg(nodeTitleCounter++);
            QSignalSpy treeSpy(&worker, &ste::DatabaseWorker::treeNodesUpdated);
            QMetaObject::invokeMethod(
                &worker, [this, id = target.id, newTitle]() { worker.renameNode(id, newTitle); },
                Qt::QueuedConnection);
            if (!QTest::qWaitFor([&]() { return treeSpy.count() >= 1; }, 5000)) {
                return false;
            }
            break;
        }
        case 3: { // Move / reparent
            if (activeNodes.size() >= 2) {
                const ste::NodeMeta src = pickNode();
                const ste::NodeMeta dst = pickNode();
                std::optional<ste::NodeId> targetParent =
                    (dst.id == src.id) ? std::nullopt : std::optional<ste::NodeId>(dst.id);
                if (window.nodeTreeModel()->wouldCreateCycle(src.id, targetParent)) {
                    targetParent = std::nullopt;
                }
                QSignalSpy treeSpy(&worker, &ste::DatabaseWorker::treeNodesUpdated);
                QMetaObject::invokeMethod(
                    &worker,
                    [this, id = src.id, targetParent]() { worker.moveNode(id, targetParent, 0); },
                    Qt::QueuedConnection);
                if (!QTest::qWaitFor([&]() { return treeSpy.count() >= 1; }, 5000)) {
                    return false;
                }
            }
            break;
        }
        case 4: { // Duplicate leaf subtree
            const auto leaves = findLeafNodeIds(std::nullopt);
            if (!leaves.empty()) {
                std::uniform_int_distribution<std::size_t> dist(0, leaves.size() - 1);
                const ste::NodeId leafId = leaves[dist(rng)];
                QSignalSpy treeSpy(&worker, &ste::DatabaseWorker::treeNodesUpdated);
                QMetaObject::invokeMethod(
                    &worker, [this, leafId]() { worker.duplicateNode(leafId); },
                    Qt::QueuedConnection);
                if (!QTest::qWaitFor([&]() { return treeSpy.count() >= 1; }, 5000)) {
                    return false;
                }
            }
            break;
        }
        case 5: { // Soft-delete -> fetch trash -> restore or empty trash
            const auto leaves = findLeafNodeIds(window.sessionController()->activeNodeId());
            if (static_cast<int>(activeNodes.size()) > kMinActiveNodes && !leaves.empty()) {
                const ste::NodeId victim = leaves.front();
                QSignalSpy treeSpy(&worker, &ste::DatabaseWorker::treeNodesUpdated);
                QMetaObject::invokeMethod(
                    &worker, [this, victim]() { worker.moveToTrash(victim); },
                    Qt::QueuedConnection);
                if (!QTest::qWaitFor([&]() { return treeSpy.count() >= 1; }, 5000)) {
                    return false;
                }
                if (!drainAllAsync()) {
                    return false;
                }

                QSignalSpy trashSpy(&worker, &ste::DatabaseWorker::trashNodesLoaded);
                QMetaObject::invokeMethod(
                    &worker, [this]() { worker.fetchTrashNodes(); }, Qt::QueuedConnection);
                if (!QTest::qWaitFor([&]() { return trashSpy.count() >= 1; }, 5000)) {
                    return false;
                }
                if (!drainAllAsync()) {
                    return false;
                }

                if (!trashNodes.empty()) {
                    const bool shouldRestore =
                        (static_cast<int>(activeNodes.size()) <= kMinActiveNodes + 2) ||
                        (rng() % 2 == 0);
                    if (shouldRestore) {
                        const ste::NodeId restoreId = trashNodes.front().id;
                        QSignalSpy restoreTreeSpy(&worker, &ste::DatabaseWorker::treeNodesUpdated);
                        QMetaObject::invokeMethod(
                            &worker, [this, restoreId]() { worker.restoreFromTrash(restoreId); },
                            Qt::QueuedConnection);
                        if (!QTest::qWaitFor([&]() { return restoreTreeSpy.count() >= 1; }, 5000)) {
                            return false;
                        }
                    } else {
                        QSignalSpy emptyTrashSpy(&worker, &ste::DatabaseWorker::trashNodesLoaded);
                        QMetaObject::invokeMethod(
                            &worker, [this]() { worker.emptyTrash(); }, Qt::QueuedConnection);
                        if (!QTest::qWaitFor([&]() { return emptyTrashSpy.count() >= 1; }, 5000)) {
                            return false;
                        }
                    }
                }
            }
            break;
        }
        default:
            break;
        }

        if (!drainAllAsync()) {
            return false;
        }

        // Enforce a bounded working set so active nodes and trash do not grow unboundedly.
        while (static_cast<int>(activeNodes.size()) > kMaxActiveNodes) {
            const auto leaves = findLeafNodeIds(window.sessionController()->activeNodeId());
            if (leaves.empty()) {
                break;
            }
            QSignalSpy treeSpy(&worker, &ste::DatabaseWorker::treeNodesUpdated);
            QMetaObject::invokeMethod(
                &worker, [this, id = leaves.front()]() { worker.moveToTrash(id); },
                Qt::QueuedConnection);
            if (!QTest::qWaitFor([&]() { return treeSpy.count() >= 1; }, 5000)) {
                return false;
            }
            if (!drainAllAsync()) {
                return false;
            }
        }

        if (static_cast<int>(trashNodes.size()) > 3) {
            QSignalSpy emptySpy(&worker, &ste::DatabaseWorker::trashNodesLoaded);
            QMetaObject::invokeMethod(
                &worker, [this]() { worker.emptyTrash(); }, Qt::QueuedConnection);
            if (!QTest::qWaitFor([&]() { return emptySpy.count() >= 1; }, 5000)) {
                return false;
            }
        }

        return drainAllAsync();
    }

    bool runEditFormattingAndHeadingsAction(std::mt19937& rng, int iteration) {
        if (activeNodes.empty()) {
            return false;
        }
        std::uniform_int_distribution<std::size_t> dist(0, activeNodes.size() - 1);
        if (!selectNodeAndWait(activeNodes[dist(rng)].id)) {
            return false;
        }

        ste::NoteEditor* editor = window.noteEditor();
        // Keep per-note text bounded to realistic size so text growth does not skew plateau checks.
        if (editor->toPlainText().size() > 3500) {
            editor->setPlainText(
                QStringLiteral("Section Title\n"
                               "Base paragraph with café, résumé, ação, hello world.\n"));
        }

        QTextCursor cursor = editor->textCursor();
        cursor.movePosition(QTextCursor::End);
        cursor.insertBlock();
        const int headingLevel = (std::abs(iteration) % 3) + 1;
        cursor.insertText(
            QStringLiteral("Heading Level %1 Iter %2").arg(headingLevel).arg(iteration));
        editor->setTextCursor(cursor);
        editor->applyHeadingLevel(headingLevel);

        cursor = editor->textCursor();
        cursor.movePosition(QTextCursor::End);
        cursor.insertBlock();
        cursor.insertText(
            QStringLiteral("Iteration %1 body with encrypted document café résumé ação helo wrold.")
                .arg(iteration));
        editor->setTextCursor(cursor);
        editor->applyHeadingLevel(0);

        // Formatting toggles + list + Undo/Redo cycle.
        cursor.select(QTextCursor::WordUnderCursor);
        editor->setTextCursor(cursor);
        editor->toggleBold();
        editor->toggleItalic();
        editor->toggleUnderline();
        editor->setParagraphAlignment((iteration % 2 == 0) ? Qt::AlignLeft : Qt::AlignJustify);
        editor->toggleListStyle(ste::EditorListStyle::Bullet);
        editor->undo();
        editor->redo();
        editor->undo();

        // Exercise HeadingIndex directly as well as via MainWindow debounce/switch.
        ste::HeadingIndex headingCheck;
        headingCheck.rebuildFromDocument(*editor->document());
        if (headingCheck.empty()) {
            return false;
        }

        window.sessionController()->flushNow();
        return drainAllAsync();
    }

    bool runRapidNoteSwitchingAction(std::mt19937& rng) {
        if (static_cast<int>(activeNodes.size()) < 16) {
            return false;
        }
        std::vector<ste::NodeId> ids;
        ids.reserve(activeNodes.size());
        for (const ste::NodeMeta& meta : activeNodes) {
            ids.push_back(meta.id);
        }
        std::shuffle(ids.begin(), ids.end(), rng);

        const std::size_t switchCount = std::min<std::size_t>(ids.size(), 16);
        ste::SessionController* session = window.sessionController();

        // Issue rapid bursts across >15 distinct nodes to exercise NoteCache LRU eviction.
        for (std::size_t i = 0; i < switchCount; ++i) {
            session->selectNode(ids[i]);
            if (i % 3 == 2 || i + 1 == switchCount) {
                if (!drainAllAsync()) {
                    return false;
                }
            } else {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            }
        }

        if (session->cache().size() > ste::NoteCache::kDefaultMaxPages) {
            lastFailureDetail = QStringLiteral("NoteCache exceeded max page count: %1")
                                    .arg(session->cache().size());
            return false;
        }
        if (session->cache().totalBytes() > ste::NoteCache::kDefaultMaxBytes) {
            lastFailureDetail = QStringLiteral("NoteCache exceeded max byte cap: %1")
                                    .arg(session->cache().totalBytes());
            return false;
        }
        return true;
    }

    bool runSpellCheckerAction() {
        if (activeNodes.empty()) {
            return false;
        }
        if (!selectNodeAndWait(activeNodes.front().id)) {
            return false;
        }

        ste::NoteEditor* editor = window.noteEditor();
        ste::SpellChecker* checker = editor->spellChecker();
        QToolButton* spellBtn = window.mainToolbar()->spellCheckButton();

        editor->setPlainText(
            QStringLiteral("hello world encrypted document helo wrold xyzqwrty testing"));

        // Toggle ON via toolbar button.
        if (!editor->isSpellCheckEnabled()) {
            spellBtn->click();
        }
        if (!QTest::qWaitFor([&]() { return checker->isDictionaryLoaded(); }, 5000)) {
            lastFailureDetail =
                QStringLiteral("SpellChecker failed to load dictionary on toggle ON");
            return false;
        }
        QCoreApplication::processEvents();

        // Query suggestions for a misspelled word and apply replacement via QTextCursor.
        const QStringList candidates = {QStringLiteral("helo"), QStringLiteral("wrold"),
                                        QStringLiteral("xyzqwrty")};
        for (const QString& word : candidates) {
            if (!checker->isWordMisspelled(word)) {
                continue;
            }
            const QStringList sugg = checker->suggestions(word);
            if (!sugg.isEmpty()) {
                const QString text = editor->toPlainText();
                const int idx = static_cast<int>(text.indexOf(word));
                if (idx >= 0) {
                    QTextCursor cursor(editor->document());
                    cursor.setPosition(idx);
                    cursor.setPosition(idx + static_cast<int>(word.size()),
                                       QTextCursor::KeepAnchor);
                    cursor.insertText(sugg.first());
                }
                break;
            }
        }

        // Toggle OFF -> verify RAM unload -> toggle back ON -> verify async reload -> toggle OFF.
        spellBtn->click();
        QCoreApplication::processEvents();
        if (checker->isDictionaryLoaded()) {
            lastFailureDetail =
                QStringLiteral("SpellChecker did not unload dictionary on toggle OFF");
            return false;
        }

        spellBtn->click();
        if (!QTest::qWaitFor([&]() { return checker->isDictionaryLoaded(); }, 5000)) {
            lastFailureDetail = QStringLiteral("SpellChecker failed to reload dictionary");
            return false;
        }
        QCoreApplication::processEvents();

        // Return to consistent OFF state for normalized plateau checkpoints.
        spellBtn->click();
        QCoreApplication::processEvents();
        if (checker->isDictionaryLoaded()) {
            lastFailureDetail = QStringLiteral("SpellChecker did not unload on final toggle OFF");
            return false;
        }

        window.sessionController()->flushNow();
        return drainAllAsync();
    }

    bool runSearchAction(std::mt19937& rng) {
        static const QStringList kQueries = {
            QStringLiteral("café"),      QStringLiteral("résumé"),  QStringLiteral("ação"),
            QStringLiteral("encrypted"), QStringLiteral("heading"),
        };
        std::uniform_int_distribution<int> qDist(0, static_cast<int>(kQueries.size()) - 1);
        const QString query = kQueries[qDist(rng)];

        // 1. Local search inside active note.
        ste::NoteEditor* editor = window.noteEditor();
        const int localHits = editor->setSearchQuery(query);
        if (localHits > 0) {
            editor->nextSearchMatch();
            editor->previousSearchMatch();
        }
        editor->clearSearchHighlights();

        // 2. Global FTS5 search via MainToolbar -> MainWindow -> DatabaseWorker.
        ste::MainToolbar* toolbar = window.mainToolbar();
        toolbar->setSearchScope(ste::SearchScope::AllNodes);
        QSignalSpy resultsSpy(&worker, &ste::DatabaseWorker::searchResultsReady);
        emit toolbar->searchQueryChanged(query, ste::SearchScope::AllNodes);
        if (!QTest::qWaitFor([&]() { return resultsSpy.count() >= 1; }, 5000)) {
            lastFailureDetail =
                QStringLiteral("Global FTS5 search timed out for query: %1").arg(query);
            return false;
        }
        if (!drainAllAsync()) {
            return false;
        }

        emit toolbar->searchNextRequested();
        if (!drainAllAsync()) {
            return false;
        }
        toolbar->clearSearch();
        return drainAllAsync();
    }

    bool runImagePipelineAction(std::mt19937& rng, bool requireResizeVerification) {
        if (activeNodes.size() < 2 || pinnedMediaNodeId == 0 || pinnedRootNodeId == 0) {
            return false;
        }
        // Use a dedicated media node so we keep image count bounded and exercise orphan cleanup.
        const ste::NodeId mediaNodeId = pinnedMediaNodeId;
        const ste::NodeId otherNodeId = pinnedRootNodeId;

        if (!selectNodeAndWait(mediaNodeId)) {
            return false;
        }

        ste::NoteEditor* editor = window.noteEditor();
        const std::vector<ste::ImageId> existingIds =
            ste::NoteDocument::extractImageIds(editor->toLogicalHtml());
        if (existingIds.size() >= 2) {
            // Reset media note body periodically so SQLCipher syncNodeImageRefs prunes orphan
            // BLOBs.
            editor->setPlainText(QStringLiteral("Media Node Reset\n"
                                                "Paragraph 1 for scrolling above images.\n"
                                                "Paragraph 2 with café and résumé.\n"));
            window.sessionController()->flushNow();
            if (!drainAllAsync()) {
                return false;
            }
        }

        // Add vertical filler so QScrollBar actually scrolls across multiple viewports.
        QTextCursor c = editor->textCursor();
        c.movePosition(QTextCursor::End);
        for (int i = 0; i < 18; ++i) {
            c.insertBlock();
            c.insertText(QStringLiteral("Spacer line %1 to verify lazy viewport loading.").arg(i));
        }
        c.insertBlock();
        editor->setTextCursor(c);

        // Insert a large 1920x1080 color image followed by a small transparent image so
        // NoteEditor's last-normalized clipboard cache does not retain an 8 MB buffer across
        // checkpoints.
        const QImage largeImg = makeLargeColorImage(rng);
        const QImage smallImg = makeSmallTransparentImage(rng);

        const int tokenLarge = editor->insertInlineImage(largeImg);
        if (tokenLarge <= 0) {
            lastFailureDetail = QStringLiteral("insertInlineImage(large) returned invalid token");
            return false;
        }
        ++pendingImageInserts;

        QTextCursor afterLarge = editor->textCursor();
        for (int i = 0; i < 16; ++i) {
            afterLarge.insertBlock();
            afterLarge.insertText(QStringLiteral("Mid spacer %1 between inline images.").arg(i));
        }
        afterLarge.insertBlock();
        editor->setTextCursor(afterLarge);

        const int tokenSmall = editor->insertInlineImage(smallImg);
        if (tokenSmall <= 0) {
            lastFailureDetail = QStringLiteral("insertInlineImage(small) returned invalid token");
            return false;
        }
        ++pendingImageInserts;

        const int smallImgDocPos = editor->textCursor().position() - 1;

        if (!drainAllAsync(20'000)) {
            lastFailureDetail = QStringLiteral("Timed out draining image compression/storage");
            return false;
        }

        // Interactive resize on the small inline image via viewport mouse drag.
        if (smallImgDocPos >= 0 && smallImgDocPos < editor->document()->characterCount()) {
            QTextCursor imgCur(editor->document());
            imgCur.setPosition(smallImgDocPos);
            editor->setTextCursor(imgCur);
            editor->ensureCursorVisible();
            QCoreApplication::processEvents();

            const QRect curRect = editor->cursorRect(imgCur);
            const QPoint clickPt(curRect.x() + 16, curRect.center().y());
            QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::NoModifier, clickPt);
            QCoreApplication::processEvents();

            if (editor->hasSelectedImage()) {
                const QRectF rect = editor->selectedImageViewportRect();
                const QPoint handlePt = rect.bottomRight().toPoint();
                const QPoint dragTarget = handlePt - QPoint(32, 20);
                QTest::mousePress(editor->viewport(), Qt::LeftButton, Qt::NoModifier, handlePt);
                QTest::mouseMove(editor->viewport(), dragTarget);
                QTest::mouseRelease(editor->viewport(), Qt::LeftButton, Qt::NoModifier, dragTarget);
                QCoreApplication::processEvents();
                editor->clearImageSelection();
            } else if (requireResizeVerification) {
                lastFailureDetail =
                    QStringLiteral("Failed to select inline image for interactive resize");
                return false;
            }
        }

        // Exercise scroll-driven lazy loading.
        QScrollBar* vbar = editor->verticalScrollBar();
        if (vbar != nullptr && vbar->maximum() > 0) {
            vbar->setValue(0);
            QCoreApplication::processEvents();
            vbar->setValue(vbar->maximum() / 2);
            QCoreApplication::processEvents();
            vbar->setValue(vbar->maximum());
            QCoreApplication::processEvents();
            vbar->setValue(0);
            QCoreApplication::processEvents();
        }
        if (!drainAllAsync()) {
            return false;
        }

        window.sessionController()->flushNow();
        if (!drainAllAsync()) {
            return false;
        }

        // Capture pointer to media NoteDocument before switching away to verify decoded cache
        // clear.
        QPointer<ste::NoteDocument> mediaDoc = editor->noteDocument();

        // Switch away -> decoded bitmaps on the outgoing document must be evicted.
        if (!selectNodeAndWait(otherNodeId)) {
            return false;
        }
        if (mediaDoc != nullptr && mediaDoc->decodedImageCount() != 0) {
            lastFailureDetail =
                QStringLiteral(
                    "Outgoing NoteDocument still retained %1 decoded images after switch")
                    .arg(mediaDoc->decodedImageCount());
            return false;
        }

        // Switch back and scroll to verify lazy reload from encrypted SQLCipher BLOBs.
        if (!selectNodeAndWait(mediaNodeId)) {
            return false;
        }
        if (vbar != nullptr && vbar->maximum() > 0) {
            vbar->setValue(vbar->maximum());
            QCoreApplication::processEvents();
        }
        if (!drainAllAsync()) {
            return false;
        }

        // Switch back to other node so no large decoded bitmaps remain pinned at checkpoints.
        return selectNodeAndWait(otherNodeId);
    }

    bool runHibernationCycleAction() {
        ste::NoteEditor* editor = window.noteEditor();
        QTextCursor cursor = editor->textCursor();
        cursor.movePosition(QTextCursor::End);
        cursor.insertText(QStringLiteral(" hibernate"));
        QCoreApplication::processEvents();

        // Minimize -> flushes dirty note, pauses auto-save, calls sqlite3_db_release_memory.
        window.setWindowState(Qt::WindowMinimized);
        QWindowStateChangeEvent minEvent(Qt::WindowNoState);
        QCoreApplication::sendEvent(&window, &minEvent);
        if (!drainAllAsync()) {
            return false;
        }

        ste::SessionController* session = window.sessionController();
        if (!session->isMinimized() || session->isDirty() || session->isAutoSaveTimerActive()) {
            lastFailureDetail = QStringLiteral("Light hibernation invariant failed on minimize");
            return false;
        }

        // Restore -> resumes auto-save timer.
        window.setWindowState(Qt::WindowNoState);
        QWindowStateChangeEvent restoreEvent(Qt::WindowMinimized);
        QCoreApplication::sendEvent(&window, &restoreEvent);
        if (!drainAllAsync()) {
            return false;
        }
        if (session->isMinimized() || !session->isAutoSaveTimerActive()) {
            lastFailureDetail = QStringLiteral("Light hibernation invariant failed on restore");
            return false;
        }
        return true;
    }

    bool runLockAndReopenCycle(const QString& vaultPath, const char* passphrase) {
        QSignalSpy lockedSpy(&window, &ste::MainWindow::sessionLocked);
        window.lockSession();
        if (!QTest::qWaitFor([&]() { return lockedSpy.count() >= 1; }, 5000)) {
            lastFailureDetail = QStringLiteral("lockSession() did not emit sessionLocked");
            return false;
        }
        if (!drainAllAsync()) {
            lastFailureDetail = QStringLiteral("drainAllAsync failed after lockSession()");
            return false;
        }
        if (!window.activeDatabasePath().isEmpty()) {
            lastFailureDetail =
                QStringLiteral("activeDatabasePath not cleared after lockSession()");
            return false;
        }

        QSignalSpy vaultSpy(&window, &ste::MainWindow::vaultOpened);
        QSignalSpy dbOpenedSpy(&worker, &ste::DatabaseWorker::databaseOpened);
        window.setOpenFileCallback(
            [&vaultPath](const QString&, const QString&) { return vaultPath; });
        window.setPasswordCallback(
            [passphrase](ste::PasswordDialog::Mode, const QString&, const QString&) {
                return makePassphrase(passphrase);
            });

        window.mainToolbar()->openFileAction()->trigger();
        if (!QTest::qWaitFor([&]() { return vaultSpy.count() >= 1 && dbOpenedSpy.count() >= 1; },
                             10'000)) {
            lastFailureDetail = QStringLiteral("Reopening vault after lockSession() timed out");
            return false;
        }
        if (!vaultSpy.at(0).at(0).toBool() || !dbOpenedSpy.at(0).at(0).toBool()) {
            lastFailureDetail = QStringLiteral("Reopening vault after lockSession() failed: %1")
                                    .arg(vaultSpy.at(0).at(2).toString());
            return false;
        }

        activeNodes = dbOpenedSpy.at(0).at(2).value<std::vector<ste::NodeMeta>>();
        if (static_cast<int>(activeNodes.size()) < kMinActiveNodes) {
            lastFailureDetail =
                QStringLiteral("Unexpected node count after reopen: %1").arg(activeNodes.size());
            return false;
        }
        return drainAllAsync();
    }

    // Brings UI, caches, debounce timers, worker, thread pools, and deferred deletes to an
    // identical quiescent state before every memory/FD/thread checkpoint (no malloc_trim here).
    bool settleToQuiescentState() {
        ste::NoteEditor* editor = window.noteEditor();
        if (editor->isSpellCheckEnabled()) {
            window.mainToolbar()->spellCheckButton()->click();
            QCoreApplication::processEvents();
        }
        if (editor->spellChecker()->isDictionaryLoaded()) {
            lastFailureDetail = QStringLiteral("SpellChecker still loaded in quiescent state");
            return false;
        }

        window.mainToolbar()->clearSearch();
        editor->clearImageSelection();
        window.sessionController()->flushNow();
        if (!drainAllAsync()) {
            return false;
        }

        // Deterministically populate the 10-entry document/note LRU caches with neutral text-only
        // nodes ending on pinnedRootNodeId so pinnedMediaNodeId's large placeholder cache is never
        // present at one checkpoint and evicted at another.
        std::vector<ste::NodeId> neutralIds;
        neutralIds.reserve(11);
        for (const ste::NodeMeta& meta : activeNodes) {
            if (meta.id == pinnedMediaNodeId || meta.id == pinnedRootNodeId) {
                continue;
            }
            neutralIds.push_back(meta.id);
            if (neutralIds.size() == 10) {
                break;
            }
        }
        if (pinnedRootNodeId != 0) {
            neutralIds.push_back(pinnedRootNodeId);
        }
        for (const ste::NodeId id : neutralIds) {
            if (!selectNodeAndWait(id)) {
                return false;
            }
        }

        window.sessionController()->flushNow();
        QMetaObject::invokeMethod(
            &worker, [this]() { worker.releaseMemory(); }, Qt::BlockingQueuedConnection);

        // Allow short UI debounce timers (HeadingIndex 300 ms, search 175 ms, spell minimize 20 ms)
        // to fire and settle before draining events and deferred deletes.
        QTest::qWait(350);
        return drainAllAsync();
    }
};

} // namespace

class TestQaSoak : public QObject {
    Q_OBJECT

private slots:
    void testSeededMixedSoakPlateauAndIntegrity() {
        const std::uint32_t seed = readSeedFromEnv();
        const int iterations = readIterationsFromEnv();
        std::mt19937 rng(seed);

        qInfo().noquote() << QStringLiteral("[SOAK] Starting deterministic QA soak: "
                                            "seed=%1 iterations=%2 asan=%3")
                                 .arg(seed)
                                 .arg(iterations)
                                 .arg(kRunningUnderAsan ? QStringLiteral("yes")
                                                        : QStringLiteral("no"));

        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString vaultPath = tempDir.filePath(QStringLiteral("qa-soak-vault.db"));
        constexpr const char* kPassphrase = "qa-soak-encrypted-pass-2026";

        {
            SoakHarness fx;
            QVERIFY2(fx.openEncryptedVault(vaultPath, kPassphrase),
                     "Failed to create and open temporary encrypted SQLCipher vault");
            QVERIFY(fx.window.isActiveDatabaseEncrypted());
            QVERIFY2(fx.configureSpellDictionary(), "Failed to configure Hunspell dictionary");
            QVERIFY2(fx.seedInitialTree(), "Failed to seed initial node hierarchy");
            QVERIFY2(!fx.hasAnyError(), qPrintable(fx.lastFailureDetail));

            // Warmup phase: execute every action category 3 times plus 1 lock/reopen cycle to
            // prime one-time Qt/Fontconfig/SQLCipher/openExistingVault allocations before baseline.
            for (int pass = 0; pass < kWarmupPasses; ++pass) {
                for (int sub = 0; sub < 6; ++sub) {
                    QVERIFY2(fx.runTreeCrudAction(rng, sub), qPrintable(fx.lastFailureDetail));
                }
                QVERIFY2(fx.runEditFormattingAndHeadingsAction(rng, -(pass + 1)),
                         qPrintable(fx.lastFailureDetail));
                QVERIFY2(fx.runRapidNoteSwitchingAction(rng), qPrintable(fx.lastFailureDetail));
                QVERIFY2(fx.runSpellCheckerAction(), qPrintable(fx.lastFailureDetail));
                QVERIFY2(fx.runSearchAction(rng), qPrintable(fx.lastFailureDetail));
                QVERIFY2(fx.runImagePipelineAction(rng, pass == 0),
                         qPrintable(fx.lastFailureDetail));
                QVERIFY2(fx.runHibernationCycleAction(), qPrintable(fx.lastFailureDetail));
                if (pass == kWarmupPasses - 1) {
                    QVERIFY2(fx.runLockAndReopenCycle(vaultPath, kPassphrase),
                             qPrintable(fx.lastFailureDetail));
                }
                QVERIFY2(!fx.hasAnyError(), qPrintable(fx.lastFailureDetail));
            }

            QVERIFY2(fx.settleToQuiescentState(), qPrintable(fx.lastFailureDetail));
            const MemorySnapshot warmupBaseline = captureMetrics(0, fx.window);
            logMemorySnapshot("WARMUP_BASELINE", warmupBaseline);

            std::vector<MemorySnapshot> checkpoints;
            checkpoints.push_back(warmupBaseline);

            const int cp33 = std::max(1, iterations / 3);
            const int cp50 = std::max(cp33 + 1, iterations / 2);
            const int cp66 = std::max(cp50 + 1, (iterations * 2) / 3);
            MemorySnapshot midSnap = warmupBaseline;
            bool capturedMidSnap = false;

            // Main seeded soak loop (includes 2 full Lock Session -> reopen vault cycles).
            for (int iter = 1; iter <= iterations; ++iter) {
                const int roll = std::uniform_int_distribution<int>(0, 99)(rng);
                bool ok = false;
                if (roll < 22) {
                    ok = fx.runTreeCrudAction(rng);
                } else if (roll < 46) {
                    ok = fx.runEditFormattingAndHeadingsAction(rng, iter);
                } else if (roll < 64) {
                    ok = fx.runRapidNoteSwitchingAction(rng);
                } else if (roll < 74) {
                    ok = fx.runSpellCheckerAction();
                } else if (roll < 84) {
                    ok = fx.runSearchAction(rng);
                } else if (roll < 94) {
                    ok = fx.runImagePipelineAction(rng, false);
                } else {
                    ok = fx.runHibernationCycleAction();
                }

                QVERIFY2(ok, qPrintable(QStringLiteral("Soak iteration %1 failed: %2")
                                            .arg(iter)
                                            .arg(fx.lastFailureDetail)));

                // Run full Lock Session -> reopen teardown cycles at 33% and 66%.
                if (iter == cp33 || iter == cp66) {
                    QVERIFY2(fx.runLockAndReopenCycle(vaultPath, kPassphrase),
                             qPrintable(QStringLiteral("Lock/reopen cycle at iter %1 failed: %2")
                                            .arg(iter)
                                            .arg(fx.lastFailureDetail)));
                }

                QVERIFY2(!fx.hasAnyError(),
                         qPrintable(QStringLiteral("Error recorded at iteration %1: %2")
                                        .arg(iter)
                                        .arg(fx.lastFailureDetail)));

                if (iter == cp33 || iter == cp50 || iter == cp66 || iter == iterations) {
                    QVERIFY2(fx.settleToQuiescentState(), qPrintable(fx.lastFailureDetail));
                    const MemorySnapshot snap = captureMetrics(iter, fx.window);
                    const char* label = (iter == iterations)
                                            ? "FINAL"
                                            : ((iter == cp50) ? "MIDPOINT" : "CHECKPOINT");
                    logMemorySnapshot(label, snap);
                    checkpoints.push_back(snap);
                    if (iter == cp50) {
                        midSnap = snap;
                        capturedMidSnap = true;
                    }
                }
            }

            QVERIFY2(checkpoints.size() >= 4,
                     "Expected baseline + intermediate + final checkpoints");
            QVERIFY2(capturedMidSnap, "Expected midpoint checkpoint to be captured");

            const MemorySnapshot& finalSnap = checkpoints.back();

            // Diagnostic-only single malloc_trim(0) AFTER the final raw checkpoint to quantify
            // glibc allocator arena retention without causing any observer effect during the soak.
#if defined(__GLIBC__)
            if constexpr (!kRunningUnderAsan) {
                ::malloc_trim(0);
                const std::int64_t trimmedDirtyKb =
                    parseProcIntField(QStringLiteral("/proc/self/smaps_rollup"), "Private_Dirty:");
                const std::int64_t trimmedRssKb =
                    parseProcIntField(QStringLiteral("/proc/self/status"), "VmRSS:");
                const std::int64_t glibcRetainedKb =
                    (finalSnap.privateDirtyKb > 0 && trimmedDirtyKb > 0)
                        ? std::max<std::int64_t>(0, finalSnap.privateDirtyKb - trimmedDirtyKb)
                        : 0;
                qInfo().noquote()
                    << QStringLiteral(
                           "[SOAK FINAL_TRIM] raw_Private_Dirty=%1 kB | trimmed_Private_Dirty=%2 "
                           "kB "
                           "| glibc_retained=%3 kB | raw_VmRSS=%4 kB | trimmed_VmRSS=%5 kB")
                           .arg(finalSnap.privateDirtyKb)
                           .arg(trimmedDirtyKb)
                           .arg(glibcRetainedKb)
                           .arg(finalSnap.vmRssKb)
                           .arg(trimmedRssKb);
            }
#endif

            // Check 1: Zero worker / DB / image / save errors across the entire soak.
            QCOMPARE(fx.operationFailures, 0);
            QCOMPARE(fx.dbErrorCount, 0);
            QCOMPARE(fx.noteLoadFailures, 0);
            QCOMPARE(fx.saveFailures, 0);
            QCOMPARE(fx.imageInsertFailures, 0);
            QCOMPARE(fx.imageLoadFailures, 0);

            // Check 2: QObject child counts must remain bounded and not grow monotonically.
            int consecutiveMainGrowth = 0;
            int consecutiveEditorGrowth = 0;
            for (std::size_t i = 1; i < checkpoints.size(); ++i) {
                if (checkpoints[i].mainWindowQObjects > checkpoints[i - 1].mainWindowQObjects) {
                    ++consecutiveMainGrowth;
                } else {
                    consecutiveMainGrowth = 0;
                }
                if (checkpoints[i].noteEditorQObjects > checkpoints[i - 1].noteEditorQObjects) {
                    ++consecutiveEditorGrowth;
                } else {
                    consecutiveEditorGrowth = 0;
                }
            }
            QVERIFY2(consecutiveMainGrowth < 4,
                     qPrintable(QStringLiteral("MainWindow QObject count grew monotonically for %1 "
                                               "consecutive checkpoints")
                                    .arg(consecutiveMainGrowth)));
            QVERIFY2(consecutiveEditorGrowth < 4,
                     qPrintable(QStringLiteral("NoteEditor QObject count grew monotonically for %1 "
                                               "consecutive checkpoints")
                                    .arg(consecutiveEditorGrowth)));
            QVERIFY2(finalSnap.mainWindowQObjects - warmupBaseline.mainWindowQObjects <=
                         kMaxQObjectDrift,
                     qPrintable(QStringLiteral("MainWindow QObject drift too large: baseline=%1 "
                                               "final=%2")
                                    .arg(warmupBaseline.mainWindowQObjects)
                                    .arg(finalSnap.mainWindowQObjects)));
            QVERIFY2(finalSnap.noteEditorQObjects - warmupBaseline.noteEditorQObjects <=
                         kMaxQObjectDrift,
                     qPrintable(QStringLiteral("NoteEditor QObject drift too large: baseline=%1 "
                                               "final=%2")
                                    .arg(warmupBaseline.noteEditorQObjects)
                                    .arg(finalSnap.noteEditorQObjects)));

            // Check 3: Open File Descriptors and Thread count must not leak or grow.
            QVERIFY2(warmupBaseline.openFds > 0 && finalSnap.openFds > 0,
                     "Failed to read open file descriptor count from /proc/self/fd");
            QVERIFY2(warmupBaseline.threadCount > 0 && finalSnap.threadCount > 0,
                     "Failed to read thread count from /proc/self/status");
            QVERIFY2(
                finalSnap.openFds <= warmupBaseline.openFds,
                qPrintable(QStringLiteral("File descriptor leak detected: baseline=%1 final=%2")
                               .arg(warmupBaseline.openFds)
                               .arg(finalSnap.openFds)));
            QVERIFY2(
                finalSnap.threadCount <= warmupBaseline.threadCount,
                qPrintable(QStringLiteral("Thread count grew across soak: baseline=%1 final=%2")
                               .arg(warmupBaseline.threadCount)
                               .arg(finalSnap.threadCount)));

            // Check 4: Raw post-warmup Private_Dirty / VmRSS plateau (total and second-half drift;
            // skipped under ASan quarantine and heaptrack LD_PRELOAD, which maintain their own
            // internal process-resident buffers while verifying leaks/peaks directly).
            if constexpr (!kRunningUnderAsan) {
                if (!isRunningUnderHeaptrack()) {
                    QVERIFY2(warmupBaseline.vmRssKb > 0 && finalSnap.vmRssKb > 0,
                             "Failed to read VmRSS from /proc/self/status");
                    const std::int64_t totalRssDriftKb = finalSnap.vmRssKb - warmupBaseline.vmRssKb;
                    const std::int64_t totalDirtyDriftKb =
                        (warmupBaseline.privateDirtyKb > 0 && finalSnap.privateDirtyKb > 0)
                            ? (finalSnap.privateDirtyKb - warmupBaseline.privateDirtyKb)
                            : totalRssDriftKb;
                    const std::int64_t secondHalfRssDriftKb = finalSnap.vmRssKb - midSnap.vmRssKb;
                    const std::int64_t secondHalfDirtyDriftKb =
                        (midSnap.privateDirtyKb > 0 && finalSnap.privateDirtyKb > 0)
                            ? (finalSnap.privateDirtyKb - midSnap.privateDirtyKb)
                            : secondHalfRssDriftKb;

                    qInfo().noquote()
                        << QStringLiteral("[SOAK PLATEAU] baseline=#0 -> final=#%1 | "
                                          "Private_Dirty drift=%2 kB | VmRSS drift=%3 kB | "
                                          "limit=%4 kB")
                               .arg(finalSnap.checkpoint)
                               .arg(totalDirtyDriftKb)
                               .arg(totalRssDriftKb)
                               .arg(kMaxPlateauDriftKb);
                    qInfo().noquote()
                        << QStringLiteral("[SOAK SECOND_HALF] mid=#%1 -> final=#%2 | "
                                          "Private_Dirty drift=%3 kB | VmRSS drift=%4 kB | "
                                          "limit=%5 kB")
                               .arg(midSnap.checkpoint)
                               .arg(finalSnap.checkpoint)
                               .arg(secondHalfDirtyDriftKb)
                               .arg(secondHalfRssDriftKb)
                               .arg(kMaxSecondHalfDriftKb);

                    QVERIFY2(totalDirtyDriftKb <= kMaxPlateauDriftKb,
                             qPrintable(QStringLiteral("Private_Dirty grew by %1 kB from baseline "
                                                       "to final (limit %2 kB)")
                                            .arg(totalDirtyDriftKb)
                                            .arg(kMaxPlateauDriftKb)));
                    QVERIFY2(totalRssDriftKb <= kMaxPlateauDriftKb,
                             qPrintable(QStringLiteral("VmRSS grew by %1 kB from baseline to final "
                                                       "(limit %2 kB)")
                                            .arg(totalRssDriftKb)
                                            .arg(kMaxPlateauDriftKb)));
                    QVERIFY2(secondHalfDirtyDriftKb <= kMaxSecondHalfDriftKb,
                             qPrintable(QStringLiteral("Private_Dirty grew by %1 kB in second half "
                                                       "(mid=#%2 -> final=#%3, limit %4 kB)")
                                            .arg(secondHalfDirtyDriftKb)
                                            .arg(midSnap.checkpoint)
                                            .arg(finalSnap.checkpoint)
                                            .arg(kMaxSecondHalfDriftKb)));
                    QVERIFY2(secondHalfRssDriftKb <= kMaxSecondHalfDriftKb,
                             qPrintable(QStringLiteral("VmRSS grew by %1 kB in second half "
                                                       "(mid=#%2 -> final=#%3, limit %4 kB)")
                                            .arg(secondHalfRssDriftKb)
                                            .arg(midSnap.checkpoint)
                                            .arg(finalSnap.checkpoint)
                                            .arg(kMaxSecondHalfDriftKb)));
                } else {
                    qInfo().noquote()
                        << QStringLiteral("[SOAK PLATEAU] Skipped /proc RSS cap under heaptrack "
                                          "(heaptrack_print verifies heap peaks & leaks directly)");
                }
            }
        }

        // Check 4: Reopen the encrypted SQLCipher vault cleanly to verify on-disk DB integrity
        // (openDatabase runs key verification + PRAGMA quick_check + full active tree load).
        {
            QThread verifyThread;
            ste::DatabaseWorker verifyWorker;
            verifyWorker.moveToThread(&verifyThread);
            verifyThread.start();

            QSignalSpy openedSpy(&verifyWorker, &ste::DatabaseWorker::databaseOpened);
            QSignalSpy failSpy(&verifyWorker, &ste::DatabaseWorker::operationFailed);

            auto pass = makePassphrase(kPassphrase);
            QMetaObject::invokeMethod(
                &verifyWorker,
                [&verifyWorker, vaultPath, pass]() {
                    verifyWorker.openDatabase(vaultPath, pass, 30, false);
                },
                Qt::QueuedConnection);

            QTRY_COMPARE_WITH_TIMEOUT(openedSpy.count(), 1, 10'000);
            QCOMPARE(openedSpy.at(0).at(0).toBool(), true);
            QCOMPARE(failSpy.count(), 0);
            const auto persistedNodes = openedSpy.at(0).at(2).value<std::vector<ste::NodeMeta>>();
            QVERIFY(static_cast<int>(persistedNodes.size()) >= kMinActiveNodes);

            QMetaObject::invokeMethod(
                &verifyWorker,
                [&verifyWorker]() { verifyWorker.closeDatabase(false, 0, QString{}); },
                Qt::BlockingQueuedConnection);
            verifyThread.quit();
            verifyThread.wait();
        }
    }
};

int main(int argc, char* argv[]) {
#if defined(__GLIBC__)
    if (!kRunningUnderAsan && !qEnvironmentVariableIsSet("STE_SOAK_UNBOUNDED_ARENAS")) {
        ::mallopt(M_ARENA_MAX, 2);
        // Disable glibc's dynamic mmap-threshold ramp so large transient buffers (e.g., 8.3 MB
        // 1920x1080 QImages) return via munmap on free instead of creating +/-8 MB sawtooth noise
        // across raw checkpoints (live allocations still count 100% in Private_Dirty/VmRSS).
        ::mallopt(M_MMAP_THRESHOLD, 256 * 1024);
    }
#endif
    QApplication app(argc, argv);
    TestQaSoak tc;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&tc, argc, argv);
}
#include "test_qa_soak.moc"
