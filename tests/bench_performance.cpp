#include "app/SessionController.h"
#include "models/NodeTreeModel.h"
#include "persistence/DatabaseRepository.h"
#include "persistence/DatabaseWorker.h"
#include "persistence/SqliteConnection.h"
#include "services/ImagePipeline.h"
#include "ui/MainToolbar.h"
#include "ui/MainWindow.h"
#include "ui/NoteEditor.h"
#include "ui/PasswordDialog.h"
#include "utils/MemoryTuning.h"
#include "utils/SecureBuffer.h"
#include "utils/Types.h"

#include <QAction>
#include <QApplication>
#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QMetaObject>
#include <QPainter>
#include <QProcess>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTextCursor>
#include <QThread>
#include <QTimer>
#include <QtTest>

#include <algorithm>
#include <chrono>
#include <clocale>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <numeric>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using SteadyClock = std::chrono::steady_clock;

constexpr const char* kBenchPassphrase = "ste-benchmark-vault-passphrase-2026";

double elapsedMs(SteadyClock::time_point start, SteadyClock::time_point end) {
    return std::chrono::duration<double, std::milli>(end - start).count();
}

ste::SecureBuffer makePassphraseValue(std::string_view text) {
    ste::SecureBuffer buf(text.size());
    buf.assign(text);
    return buf;
}

std::shared_ptr<ste::SecureBuffer> makePassphrasePtr(std::string_view text) {
    auto buf = std::make_shared<ste::SecureBuffer>(text.size());
    buf->assign(text);
    return buf;
}

struct BenchStats {
    double minMs = 0.0;
    double medianMs = 0.0;
    double p95Ms = 0.0;
    double maxMs = 0.0;
    double meanMs = 0.0;
    std::size_t samples = 0;
};

BenchStats computeStats(std::vector<double> values) {
    BenchStats s;
    if (values.empty()) {
        return s;
    }
    std::sort(values.begin(), values.end());
    s.samples = values.size();
    s.minMs = values.front();
    s.maxMs = values.back();
    const std::size_t n = values.size();
    if (n % 2 == 1) {
        s.medianMs = values[n / 2];
    } else {
        s.medianMs = 0.5 * (values[n / 2 - 1] + values[n / 2]);
    }
    const std::size_t p95Idx = std::min<std::size_t>(
        n - 1, static_cast<std::size_t>(std::ceil(0.95 * static_cast<double>(n))) - 1);
    s.p95Ms = values[p95Idx];
    const double sum = std::accumulate(values.begin(), values.end(), 0.0);
    s.meanMs = sum / static_cast<double>(n);
    return s;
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

struct ProcMem {
    std::int64_t privateDirtyKb = -1;
    std::int64_t vmRssKb = -1;
    std::int64_t vmHwmKb = -1;
};

ProcMem readProcMem() {
    ProcMem m;
    m.privateDirtyKb =
        parseProcIntField(QStringLiteral("/proc/self/smaps_rollup"), "Private_Dirty:");
    m.vmRssKb = parseProcIntField(QStringLiteral("/proc/self/status"), "VmRSS:");
    m.vmHwmKb = parseProcIntField(QStringLiteral("/proc/self/status"), "VmHWM:");
    return m;
}

void printStatsRow(const char* name, const BenchStats& st, const ProcMem& mem,
                   const QString& extra = QString{}) {
    std::printf("[BENCH] %-38s | n=%-2zu | min=%7.2f ms | median=%7.2f ms | p95=%7.2f ms | "
                "max=%7.2f ms | Private_Dirty=%lld kB | VmRSS=%lld kB",
                name, st.samples, st.minMs, st.medianMs, st.p95Ms, st.maxMs,
                static_cast<long long>(mem.privateDirtyKb), static_cast<long long>(mem.vmRssKb));
    if (!extra.isEmpty()) {
        std::printf(" | %s", extra.toUtf8().constData());
    }
    std::printf("\n");
    std::fflush(stdout);
}

struct VaultShape {
    int roots = 50;
    int subFoldersPerRoot = 10;
    int leavesPerSubFolder = 19;

    int totalNodes() const noexcept {
        return roots + (roots * subFoldersPerRoot) +
               (roots * subFoldersPerRoot * leavesPerSubFolder);
    }
};

struct SeededVaultInfo {
    QString path;
    int nodeCount = 0;
    int rootCount = 0;
    int rareCount = 0;
    int commonCount = 0;
    int accentedCount = 0;
    qint64 fileSizeBytes = 0;
    double seedElapsedMs = 0.0;
};

bool seedEncryptedVault(const QString& dbPath, const VaultShape& shape, SeededVaultInfo& info) {
    QFile::remove(dbPath);
    QFile::remove(dbPath + QStringLiteral("-wal"));
    QFile::remove(dbPath + QStringLiteral("-shm"));

    const auto start = SteadyClock::now();
    ste::SqliteConnection conn;
    auto key = makePassphraseValue(kBenchPassphrase);
    auto openRes = conn.open(dbPath, key);
    if (!openRes.ok()) {
        std::fprintf(stderr, "ERROR: Failed to open vault for seeding: %s\n",
                     openRes.error.toUtf8().constData());
        return false;
    }

    ste::DatabaseRepository repo(conn);
    auto schemaRes = repo.initializeSchema();
    if (!schemaRes.ok()) {
        std::fprintf(stderr, "ERROR: Failed to initialize schema: %s\n",
                     schemaRes.error.toUtf8().constData());
        return false;
    }

    const int totalExpected = shape.totalNodes();
    const int rareInterval = std::max(1, totalExpected / 5);

    int created = 0;
    int rareCount = 0;
    int commonCount = 0;
    int accentedCount = 0;

    auto populateNodeContent = [&](ste::NodeId id, int idx, const QString& title) -> bool {
        QString body = QStringLiteral("%1 — Structured offline notebook section %2 with local "
                                      "storage and rich formatting.")
                           .arg(title)
                           .arg(idx);
        if (idx % 3 == 0) {
            body += QStringLiteral(" Encrypted architecture benchmark payload for full-text search "
                                   "and hierarchical document tree indexing.");
            ++commonCount;
        }
        if (idx % 50 == 0) {
            body += QStringLiteral(" Diacritics check: café résumé ação coração naïve.");
            ++accentedCount;
        }
        if (rareCount < 5 && (idx == 7 || (idx > 0 && idx % rareInterval == 0))) {
            body += QStringLiteral(" Rare token marker: quasarflux99.");
            ++rareCount;
        }
        const QString html =
            QStringLiteral("<html><body><h1>%1</h1><p>%2</p></body></html>").arg(title, body);
        auto saveRes = repo.saveNodeContent(id, html, body);
        if (!saveRes.ok()) {
            std::fprintf(stderr, "ERROR: saveNodeContent(%lld) failed: %s\n",
                         static_cast<long long>(id), saveRes.error.toUtf8().constData());
            return false;
        }
        return true;
    };

    for (int r = 0; r < shape.roots; ++r) {
        const QString rootTitle = QStringLiteral("Workspace %1").arg(r + 1);
        auto rootRes = repo.createNode(std::nullopt, r, rootTitle);
        if (!rootRes.ok()) {
            std::fprintf(stderr, "ERROR: createNode(root %d) failed: %s\n", r,
                         rootRes.error.toUtf8().constData());
            return false;
        }
        if (!populateNodeContent(*rootRes.value, created++, rootTitle)) {
            return false;
        }

        for (int s = 0; s < shape.subFoldersPerRoot; ++s) {
            const QString subTitle = QStringLiteral("Topic %1.%2").arg(r + 1).arg(s + 1);
            auto subRes = repo.createNode(*rootRes.value, s, subTitle);
            if (!subRes.ok()) {
                std::fprintf(stderr, "ERROR: createNode(sub %d.%d) failed: %s\n", r, s,
                             subRes.error.toUtf8().constData());
                return false;
            }
            if (!populateNodeContent(*subRes.value, created++, subTitle)) {
                return false;
            }

            for (int l = 0; l < shape.leavesPerSubFolder; ++l) {
                const QString leafTitle =
                    QStringLiteral("Note %1.%2.%3").arg(r + 1).arg(s + 1).arg(l + 1);
                auto leafRes = repo.createNode(*subRes.value, l, leafTitle);
                if (!leafRes.ok()) {
                    std::fprintf(stderr, "ERROR: createNode(leaf %d.%d.%d) failed: %s\n", r, s, l,
                                 leafRes.error.toUtf8().constData());
                    return false;
                }
                if (!populateNodeContent(*leafRes.value, created++, leafTitle)) {
                    return false;
                }
            }
        }
    }

    auto cpRes = conn.checkpointTruncate();
    if (!cpRes.ok()) {
        std::fprintf(stderr, "ERROR: checkpointTruncate failed: %s\n",
                     cpRes.error.toUtf8().constData());
        return false;
    }
    conn.close();

    const auto end = SteadyClock::now();
    info.path = dbPath;
    info.nodeCount = created;
    info.rootCount = shape.roots;
    info.rareCount = rareCount;
    info.commonCount = commonCount;
    info.accentedCount = accentedCount;
    info.fileSizeBytes = QFileInfo(dbPath).size();
    info.seedElapsedMs = elapsedMs(start, end);
    return true;
}

QImage makeSmallUiImage() {
    QImage img(480, 320, QImage::Format_ARGB32);
    img.fill(QColor(246, 248, 250, 255));
    QPainter p(&img);
    p.setPen(QPen(QColor(35, 45, 60), 2));
    p.setBrush(QColor(255, 255, 255));
    p.drawRoundedRect(16, 16, 448, 288, 6, 6);
    p.setBrush(QColor(46, 108, 196));
    p.drawRect(32, 36, 416, 36);
    for (int row = 0; row < 6; ++row) {
        const int y = 92 + row * 32;
        p.setPen(QPen(QColor(180, 190, 204), 1));
        p.drawLine(32, y, 448, y);
        p.setPen(QPen(QColor(30, 36, 44), 2));
        p.drawText(40, y - 8,
                   QStringLiteral("Item %1: Encrypted offline notes benchmark").arg(row + 1));
    }
    p.end();
    return img;
}

QImage makeLargePhotoImage() {
    QImage img(2560, 1440, QImage::Format_RGB32);
    for (int y = 0; y < img.height(); ++y) {
        auto* row = reinterpret_cast<QRgb*>(img.scanLine(y));
        const int g = (35 + (y * 170) / img.height()) & 0xFF;
        for (int x = 0; x < img.width(); ++x) {
            const int r = (25 + (x * 190) / img.width()) & 0xFF;
            const int b = (60 + (((x * 3) ^ (y * 5)) & 0x7F)) & 0xFF;
            row[x] = qRgb(r, g, b);
        }
    }
    QPainter p(&img);
    p.setPen(QPen(QColor(250, 240, 210), 6));
    p.drawEllipse(320, 180, 920, 620);
    p.setPen(QPen(QColor(220, 60, 50), 5));
    p.drawRect(1320, 260, 960, 740);
    p.setPen(QPen(QColor(20, 30, 40), 4));
    for (int i = 0; i < 12; ++i) {
        p.drawLine(120 + i * 200, 120, 2400 - i * 160, 1320);
    }
    p.end();
    return img;
}

QImage makeTransparentDarkImage() {
    QImage img(512, 384, QImage::Format_ARGB32);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setPen(QPen(QColor(12, 14, 18, 255), 5));
    p.drawRect(40, 36, 432, 312);
    p.setBrush(QColor(18, 20, 28, 240));
    p.drawEllipse(96, 84, 140, 140);
    p.drawRoundedRect(272, 96, 160, 180, 10, 10);
    p.setPen(QPen(QColor(8, 8, 12, 255), 4));
    p.drawLine(64, 280, 448, 280);
    p.drawLine(64, 310, 380, 310);
    p.end();
    return img;
}

int runStartupProbe(SteadyClock::time_point mainStart) {
    QThread workerThread;
    ste::DatabaseWorker worker;
    worker.moveToThread(&workerThread);
    workerThread.start();

    ste::MainWindow window;
    window.bindDatabaseWorker(&worker);
    window.resize(1280, 800);
    window.show();
    QCoreApplication::processEvents();

    const double readyMs = elapsedMs(mainStart, SteadyClock::now());
    std::printf("[STARTUP_PROBE] ready_ms=%.3f\n", readyMs);
    std::fflush(stdout);

    window.bindDatabaseWorker(nullptr);
    QMetaObject::invokeMethod(
        &worker, [&worker]() { worker.closeDatabase(false, 0, QString{}); },
        Qt::BlockingQueuedConnection);
    workerThread.quit();
    workerThread.wait();
    return 0;
}

bool openVaultInWindow(ste::MainWindow& window, ste::DatabaseWorker& worker,
                       const QString& vaultPath, std::vector<ste::NodeMeta>& outNodes) {
    QSignalSpy vaultSpy(&window, &ste::MainWindow::vaultOpened);
    QSignalSpy dbOpenedSpy(&worker, &ste::DatabaseWorker::databaseOpened);

    window.setOpenFileCallback([&vaultPath](const QString&, const QString&) { return vaultPath; });
    window.setPasswordCallback([](ste::PasswordDialog::Mode, const QString&, const QString&) {
        return makePassphrasePtr(kBenchPassphrase);
    });
    window.setConfirmationCallback([](const QString&, const QString&, bool) { return true; });
    window.setMissingDictionaryCallback([]() {});

    window.mainToolbar()->openFileAction()->trigger();
    if (!QTest::qWaitFor([&]() { return vaultSpy.count() >= 1 && dbOpenedSpy.count() >= 1; },
                         15'000)) {
        std::fprintf(stderr, "ERROR: Timed out waiting for vaultOpened in MainWindow.\n");
        return false;
    }
    if (!vaultSpy.at(0).at(0).toBool() || !dbOpenedSpy.at(0).at(0).toBool()) {
        std::fprintf(stderr, "ERROR: Vault open failed: %s\n",
                     vaultSpy.at(0).at(2).toString().toUtf8().constData());
        return false;
    }
    outNodes = dbOpenedSpy.at(0).at(2).value<std::vector<ste::NodeMeta>>();

    // Wait for initial active note content to settle cleanly.
    ste::SessionController* session = window.sessionController();
    (void)QTest::qWaitFor(
        [&]() {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            return !session->isSaveInFlight() && !session->isDirty();
        },
        5'000);
    QMetaObject::invokeMethod(&worker, []() {}, Qt::BlockingQueuedConnection);
    QCoreApplication::processEvents();
    return true;
}

int runPerfWorkloadMode(const QString& vaultPath, bool quick) {
    QTemporaryDir tempDir;
    QString effectiveVault = vaultPath;
    SeededVaultInfo info;
    if (effectiveVault.isEmpty() || !QFileInfo::exists(effectiveVault)) {
        if (!tempDir.isValid()) {
            return 1;
        }
        effectiveVault = tempDir.filePath(QStringLiteral("perf-workload.db"));
        const VaultShape shape = quick ? VaultShape{5, 6, 6} : VaultShape{50, 10, 19};
        if (!seedEncryptedVault(effectiveVault, shape, info)) {
            return 1;
        }
    }

    QThread workerThread;
    ste::DatabaseWorker worker;
    worker.moveToThread(&workerThread);
    workerThread.start();

    ste::MainWindow window;
    window.bindDatabaseWorker(&worker);
    window.resize(1280, 800);
    window.show();
    QCoreApplication::processEvents();

    std::vector<ste::NodeMeta> nodes;
    if (!openVaultInWindow(window, worker, effectiveVault, nodes)) {
        window.bindDatabaseWorker(nullptr);
        workerThread.quit();
        workerThread.wait();
        return 1;
    }

    const int treePasses = quick ? 2 : 10;
    const int editPasses = quick ? 5 : 40;
    const int searchPasses = quick ? 3 : 20;
    const int imgPasses = quick ? 1 : 4;

    // 1. Main-thread NodeTreeModel resets over full hierarchy.
    for (int i = 0; i < treePasses; ++i) {
        std::vector<ste::NodeMeta> copy = nodes;
        window.nodeTreeModel()->resetFromMetadata(std::move(copy));
        QCoreApplication::processEvents();
    }

    // 2. Main-thread NoteEditor editing, heading application, local search, and rapid node
    // switches.
    ste::NoteEditor* editor = window.noteEditor();
    ste::SessionController* session = window.sessionController();
    const std::size_t switchCount = std::min<std::size_t>(nodes.size(), quick ? 5 : 25);
    for (int i = 0; i < editPasses; ++i) {
        if (switchCount > 1) {
            const ste::NodeId nextId = nodes[static_cast<std::size_t>(i) % switchCount].id;
            QSignalSpy readySpy(session, &ste::SessionController::noteContentReady);
            session->selectNode(nextId);
            (void)QTest::qWaitFor([&]() { return readySpy.count() >= 1; }, 3'000);
        }

        QTextCursor cur = editor->textCursor();
        cur.movePosition(QTextCursor::End);
        cur.insertBlock();
        cur.insertText(QStringLiteral("Profiling Heading %1").arg(i));
        editor->setTextCursor(cur);
        editor->applyHeadingLevel((i % 3) + 1);

        cur = editor->textCursor();
        cur.movePosition(QTextCursor::End);
        cur.insertBlock();
        cur.insertText(
            QStringLiteral(
                "Main thread profiling text iteration %1 with café résumé encrypted architecture.")
                .arg(i));
        editor->setTextCursor(cur);
        editor->applyHeadingLevel(0);
        editor->setSearchQuery(QStringLiteral("encrypted"));
        editor->nextSearchMatch();
        editor->clearSearchHighlights();
        QCoreApplication::processEvents();
    }
    session->flushNow();
    (void)QTest::qWaitFor([&]() { return !session->isSaveInFlight(); }, 5'000);

    // 3. Global FTS5 search requests through worker + MainWindow handler.
    ste::MainToolbar* toolbar = window.mainToolbar();
    toolbar->setSearchScope(ste::SearchScope::AllNodes);
    const QStringList queries = {QStringLiteral("quasarflux99"), QStringLiteral("encrypted"),
                                 QStringLiteral("café"), QStringLiteral("acao")};
    for (int i = 0; i < searchPasses; ++i) {
        QSignalSpy spy(&worker, &ste::DatabaseWorker::searchResultsReady);
        emit toolbar->searchQueryChanged(queries[i % queries.size()], ste::SearchScope::AllNodes);
        (void)QTest::qWaitFor([&]() { return spy.count() >= 1; }, 5'000);
        QCoreApplication::processEvents();
    }
    toolbar->clearSearch();

    // 4. ImagePipeline encode/decode workload.
    const QImage smallImg = makeSmallUiImage();
    const QImage largeImg = makeLargePhotoImage();
    const QImage darkImg = makeTransparentDarkImage();
    for (int i = 0; i < imgPasses; ++i) {
        auto enc1 = ste::ImagePipeline::processAndEncode(smallImg);
        auto enc2 = ste::ImagePipeline::processAndEncode(largeImg);
        auto enc3 = ste::ImagePipeline::processAndEncode(darkImg);
        if (enc1.ok()) {
            (void)ste::ImagePipeline::decodeWebP(enc1.value->webpBlob);
        }
        if (enc2.ok()) {
            (void)ste::ImagePipeline::decodeWebP(enc2.value->webpBlob);
        }
        if (enc3.ok()) {
            (void)ste::ImagePipeline::decodeWebP(enc3.value->webpBlob);
        }
    }

    window.bindDatabaseWorker(nullptr);
    QMetaObject::invokeMethod(
        &worker, [&worker]() { worker.closeDatabase(false, 0, QString{}); },
        Qt::BlockingQueuedConnection);
    workerThread.quit();
    workerThread.wait();
    std::printf("[PERF_WORKLOAD] Completed cleanly (nodes=%zu)\n", nodes.size());
    std::fflush(stdout);
    return 0;
}

int runStraceIdleMode(const QString& vaultPath, int idleSeconds) {
    if (vaultPath.isEmpty() || !QFileInfo::exists(vaultPath)) {
        std::fprintf(stderr, "ERROR: --vault <existing-db> is required for strace-idle mode.\n");
        return 1;
    }

    QThread workerThread;
    ste::DatabaseWorker worker;
    worker.moveToThread(&workerThread);
    workerThread.start();

    ste::MainWindow window;
    window.bindDatabaseWorker(&worker);
    window.resize(1280, 800);
    window.show();
    QCoreApplication::processEvents();

    std::vector<ste::NodeMeta> nodes;
    if (!openVaultInWindow(window, worker, vaultPath, nodes)) {
        window.bindDatabaseWorker(nullptr);
        workerThread.quit();
        workerThread.wait();
        return 1;
    }

    ste::SessionController* session = window.sessionController();
    if (!session->isAutoSaveTimerActive() || session->isDirty()) {
        std::fprintf(stderr,
                     "ERROR: Expected clean session with active auto-save timer (active=%d, "
                     "dirty=%d).\n",
                     session->isAutoSaveTimerActive() ? 1 : 0, session->isDirty() ? 1 : 0);
        window.bindDatabaseWorker(nullptr);
        QMetaObject::invokeMethod(
            &worker, [&worker]() { worker.closeDatabase(false, 0, QString{}); },
            Qt::BlockingQueuedConnection);
        workerThread.quit();
        workerThread.wait();
        return 1;
    }

    // Drain any initial UI debounce timers before entering the measured idle window.
    QTest::qWait(400);
    QMetaObject::invokeMethod(&worker, []() {}, Qt::BlockingQueuedConnection);
    QCoreApplication::processEvents();

    std::fprintf(stderr, "[STRACE_IDLE_BEGIN] seconds=%d autoSaveIntervalMs=%d\n", idleSeconds,
                 session->autoSaveIntervalMs());
    std::fflush(stderr);

    QEventLoop idleLoop;
    QTimer::singleShot(idleSeconds * 1000, &idleLoop, &QEventLoop::quit);
    idleLoop.exec();

    QMetaObject::invokeMethod(&worker, []() {}, Qt::BlockingQueuedConnection);
    std::fprintf(stderr, "[STRACE_IDLE_END] dirty=%d\n", session->isDirty() ? 1 : 0);
    std::fflush(stderr);

    window.bindDatabaseWorker(nullptr);
    QMetaObject::invokeMethod(
        &worker, [&worker]() { worker.closeDatabase(false, 0, QString{}); },
        Qt::BlockingQueuedConnection);
    workerThread.quit();
    workerThread.wait();
    return 0;
}

int runStraceAutosaveMode(const QString& vaultPath) {
    if (vaultPath.isEmpty() || !QFileInfo::exists(vaultPath)) {
        std::fprintf(stderr,
                     "ERROR: --vault <existing-db> is required for strace-autosave mode.\n");
        return 1;
    }

    QThread workerThread;
    ste::DatabaseWorker worker;
    worker.moveToThread(&workerThread);
    workerThread.start();

    ste::MainWindow window;
    window.bindDatabaseWorker(&worker);
    window.resize(1280, 800);
    window.show();
    QCoreApplication::processEvents();

    std::vector<ste::NodeMeta> nodes;
    if (!openVaultInWindow(window, worker, vaultPath, nodes)) {
        window.bindDatabaseWorker(nullptr);
        workerThread.quit();
        workerThread.wait();
        return 1;
    }

    ste::SessionController* session = window.sessionController();
    session->setAutoSaveIntervalMs(250);
    QTest::qWait(400);
    QMetaObject::invokeMethod(&worker, []() {}, Qt::BlockingQueuedConnection);
    QCoreApplication::processEvents();

    QSignalSpy savedSpy(session, &ste::SessionController::nodeSaveCompleted);

    std::fprintf(stderr, "[STRACE_AUTOSAVE_BEGIN]\n");
    std::fflush(stderr);

    QTextCursor cursor = window.noteEditor()->textCursor();
    cursor.movePosition(QTextCursor::End);
    cursor.insertBlock();
    cursor.insertText(QStringLiteral("Single edited auto-save benchmark line."));
    window.noteEditor()->setTextCursor(cursor);

    const bool saved = QTest::qWaitFor([&]() { return savedSpy.count() >= 1; }, 5'000);
    QMetaObject::invokeMethod(&worker, []() {}, Qt::BlockingQueuedConnection);
    QCoreApplication::processEvents();

    std::fprintf(stderr, "[STRACE_AUTOSAVE_END] saved=%d ok=%d\n", saved ? 1 : 0,
                 (saved && savedSpy.at(0).at(1).toBool()) ? 1 : 0);
    std::fflush(stderr);

    window.bindDatabaseWorker(nullptr);
    QMetaObject::invokeMethod(
        &worker, [&worker]() { worker.closeDatabase(false, 0, QString{}); },
        Qt::BlockingQueuedConnection);
    workerThread.quit();
    workerThread.wait();
    return (saved && savedSpy.at(0).at(1).toBool()) ? 0 : 1;
}

int runFullBenchmarkSuite(bool quick, const QString& optionalVaultPath) {
    const VaultShape shape = quick ? VaultShape{5, 6, 6} : VaultShape{50, 10, 19};
    const int openIters = quick ? 2 : 5;
    const int loadIters = quick ? 3 : 10;
    const int treeIters = quick ? 3 : 10;
    const int ftsIters = quick ? 5 : 25;
    const int imgEncodeIters = quick ? 2 : 10;
    const int imgDecodeIters = quick ? 3 : 25;
    const int startupIters = quick ? 2 : 7;

    std::printf("========================================================================\n");
    std::printf("Simple Text Editor — Native C++20/Qt6 Performance Benchmarks (%s)\n",
                quick ? "QUICK SMOKE" : "FULL 10,000+ NODES");
    std::printf("Page-cache note: SQLite/vault benchmarks below run against a freshly\n");
    std::printf("created vault in OS page cache (WARM cache) unless dropped externally.\n");
    std::printf("========================================================================\n");

    QTemporaryDir tempDir;
    if (!tempDir.isValid()) {
        std::fprintf(stderr, "ERROR: Failed to create temporary directory.\n");
        return 1;
    }

    const QString vaultPath = optionalVaultPath.isEmpty()
                                  ? tempDir.filePath(QStringLiteral("bench-10k-vault.db"))
                                  : optionalVaultPath;

    SeededVaultInfo vaultInfo;
    if (!seedEncryptedVault(vaultPath, shape, vaultInfo)) {
        return 1;
    }
    std::printf("[VAULT] nodes=%d (roots=%d) | size=%.2f MB (%lld bytes) | seed_time=%.2f ms "
                "| rare=%d common=%d accented=%d\n",
                vaultInfo.nodeCount, vaultInfo.rootCount,
                static_cast<double>(vaultInfo.fileSizeBytes) / (1024.0 * 1024.0),
                static_cast<long long>(vaultInfo.fileSizeBytes), vaultInfo.seedElapsedMs,
                vaultInfo.rareCount, vaultInfo.commonCount, vaultInfo.accentedCount);

    // ------------------------------------------------------------------------
    // 1. 10,000+ node encrypted SQLCipher vault: KDF open, loadAllActiveNodes, NodeTreeModel
    // ------------------------------------------------------------------------
    const ProcMem memBeforeVault = readProcMem();
    std::vector<double> openSamples;
    openSamples.reserve(static_cast<std::size_t>(openIters));
    for (int i = 0; i < openIters; ++i) {
        ste::SqliteConnection conn;
        auto key = makePassphraseValue(kBenchPassphrase);
        const auto t0 = SteadyClock::now();
        auto res = conn.open(vaultPath, key);
        const auto t1 = SteadyClock::now();
        if (!res.ok()) {
            std::fprintf(stderr, "ERROR: SqliteConnection::open failed: %s\n",
                         res.error.toUtf8().constData());
            return 1;
        }
        openSamples.push_back(elapsedMs(t0, t1));
        conn.close();
    }
    printStatsRow("vault_sqlcipher_kdf_open (warm)", computeStats(openSamples), readProcMem());

    ste::SqliteConnection conn;
    {
        auto key = makePassphraseValue(kBenchPassphrase);
        auto res = conn.open(vaultPath, key);
        if (!res.ok()) {
            std::fprintf(stderr, "ERROR: SqliteConnection::open failed: %s\n",
                         res.error.toUtf8().constData());
            return 1;
        }
    }
    ste::DatabaseRepository repo(conn);

    std::vector<ste::NodeMeta> loadedNodes;
    std::vector<double> loadSamples;
    loadSamples.reserve(static_cast<std::size_t>(loadIters));
    for (int i = 0; i < loadIters; ++i) {
        const auto t0 = SteadyClock::now();
        auto res = repo.loadAllActiveNodes();
        const auto t1 = SteadyClock::now();
        if (!res.ok()) {
            std::fprintf(stderr, "ERROR: loadAllActiveNodes failed: %s\n",
                         res.error.toUtf8().constData());
            return 1;
        }
        if (static_cast<int>(res.value->size()) != vaultInfo.nodeCount) {
            std::fprintf(stderr, "ERROR: Expected %d active nodes, got %zu\n", vaultInfo.nodeCount,
                         res.value->size());
            return 1;
        }
        loadedNodes = std::move(*res.value);
        loadSamples.push_back(elapsedMs(t0, t1));
    }
    const ProcMem memAfterLoad = readProcMem();
    printStatsRow("repo_loadAllActiveNodes (warm)", computeStats(loadSamples), memAfterLoad,
                  QStringLiteral("nodes=%1 delta_Private_Dirty=%2 kB")
                      .arg(loadedNodes.size())
                      .arg(memAfterLoad.privateDirtyKb - memBeforeVault.privateDirtyKb));

    ste::NodeTreeModel model;
    std::vector<double> treeSamples;
    treeSamples.reserve(static_cast<std::size_t>(treeIters));
    for (int i = 0; i < treeIters; ++i) {
        std::vector<ste::NodeMeta> copy = loadedNodes;
        const auto t0 = SteadyClock::now();
        model.resetFromMetadata(std::move(copy));
        const auto t1 = SteadyClock::now();
        if (model.rowCount() != vaultInfo.rootCount) {
            std::fprintf(stderr, "ERROR: Expected %d root rows, got %d\n", vaultInfo.rootCount,
                         model.rowCount());
            return 1;
        }
        treeSamples.push_back(elapsedMs(t0, t1));
    }
    const ProcMem memAfterTree = readProcMem();
    printStatsRow("model_NodeTreeModel_reset", computeStats(treeSamples), memAfterTree,
                  QStringLiteral("roots=%1 total=%2 delta_from_load=%3 kB delta_total=%4 kB")
                      .arg(model.rowCount())
                      .arg(loadedNodes.size())
                      .arg(memAfterTree.privateDirtyKb - memAfterLoad.privateDirtyKb)
                      .arg(memAfterTree.privateDirtyKb - memBeforeVault.privateDirtyKb));

    // ------------------------------------------------------------------------
    // 2. FTS5 search latency (rare, common/high-match, accented/diacritic)
    // ------------------------------------------------------------------------
    struct FtsCase {
        const char* label;
        QString query;
        std::size_t hits = 0;
    };
    std::vector<FtsCase> ftsCases = {
        {"fts5_rare_quasarflux99 (warm)", QStringLiteral("quasarflux99"), 0},
        {"fts5_common_encrypted (warm)", QStringLiteral("encrypted"), 0},
        {"fts5_accented_cafe_with (warm)", QStringLiteral("café"), 0},
        {"fts5_accented_cafe_plain (warm)", QStringLiteral("cafe"), 0},
        {"fts5_accented_acao_with (warm)", QStringLiteral("ação"), 0},
        {"fts5_accented_acao_plain (warm)", QStringLiteral("acao"), 0},
    };

    for (FtsCase& fc : ftsCases) {
        // Warmup 2 calls.
        for (int w = 0; w < 2; ++w) {
            auto warm = repo.searchFts(fc.query);
            if (!warm.ok()) {
                std::fprintf(stderr, "ERROR: searchFts(%s) failed: %s\n",
                             fc.query.toUtf8().constData(), warm.error.toUtf8().constData());
                return 1;
            }
        }
        std::vector<double> samples;
        samples.reserve(static_cast<std::size_t>(ftsIters));
        for (int i = 0; i < ftsIters; ++i) {
            const auto t0 = SteadyClock::now();
            auto res = repo.searchFts(fc.query);
            const auto t1 = SteadyClock::now();
            if (!res.ok()) {
                std::fprintf(stderr, "ERROR: searchFts(%s) failed: %s\n",
                             fc.query.toUtf8().constData(), res.error.toUtf8().constData());
                return 1;
            }
            fc.hits = res.value->size();
            samples.push_back(elapsedMs(t0, t1));
        }
        if (fc.hits == 0) {
            std::fprintf(stderr, "ERROR: Expected non-zero FTS5 hits for '%s'\n",
                         fc.query.toUtf8().constData());
            return 1;
        }
        printStatsRow(fc.label, computeStats(samples), readProcMem(),
                      QStringLiteral("hits=%1").arg(fc.hits));
    }

    // Verify diacritic folding equivalence (unicode61 remove_diacritics 2).
    if (ftsCases[2].hits != ftsCases[3].hits || ftsCases[4].hits != ftsCases[5].hits) {
        std::fprintf(stderr,
                     "ERROR: Diacritic folding mismatch (café=%zu vs cafe=%zu, ação=%zu vs "
                     "acao=%zu)\n",
                     ftsCases[2].hits, ftsCases[3].hits, ftsCases[4].hits, ftsCases[5].hits);
        return 1;
    }

    // ------------------------------------------------------------------------
    // 3. SQLite pager memory (SQLITE_DBSTATUS_CACHE_USED before vs. after releaseMemory)
    // ------------------------------------------------------------------------
    const std::size_t scanCount =
        std::min<std::size_t>(loadedNodes.size(), quick ? loadedNodes.size() : 1000);
    for (std::size_t i = 0; i < scanCount; ++i) {
        auto contentRes = repo.loadNodeContent(loadedNodes[i].id);
        if (!contentRes.ok()) {
            std::fprintf(stderr, "ERROR: loadNodeContent(%lld) failed: %s\n",
                         static_cast<long long>(loadedNodes[i].id),
                         contentRes.error.toUtf8().constData());
            return 1;
        }
    }
    const std::int64_t pagerBeforeBytes = conn.cacheUsedBytes();
    const ProcMem memBeforeRelease = readProcMem();
    const auto relT0 = SteadyClock::now();
    conn.releaseMemory();
    const auto relT1 = SteadyClock::now();
    const std::int64_t pagerAfterBytes = conn.cacheUsedBytes();
    const ProcMem memAfterRelease = readProcMem();
    if (pagerBeforeBytes <= 0 || pagerAfterBytes >= pagerBeforeBytes) {
        std::fprintf(stderr,
                     "ERROR: Expected SQLITE_DBSTATUS_CACHE_USED to drop after releaseMemory() "
                     "(before=%lld, after=%lld)\n",
                     static_cast<long long>(pagerBeforeBytes),
                     static_cast<long long>(pagerAfterBytes));
        return 1;
    }
    const double freedPct = 100.0 * static_cast<double>(pagerBeforeBytes - pagerAfterBytes) /
                            static_cast<double>(pagerBeforeBytes);
    std::printf("[PAGER] scanned_nodes=%zu | cache_before=%lld B (%.1f kB) | "
                "cache_after=%lld B (%.1f kB) | freed=%lld B (%.1f%%) | release_ms=%.3f | "
                "Private_Dirty=%lld->%lld kB | VmRSS=%lld->%lld kB\n",
                scanCount, static_cast<long long>(pagerBeforeBytes),
                static_cast<double>(pagerBeforeBytes) / 1024.0,
                static_cast<long long>(pagerAfterBytes),
                static_cast<double>(pagerAfterBytes) / 1024.0,
                static_cast<long long>(pagerBeforeBytes - pagerAfterBytes), freedPct,
                elapsedMs(relT0, relT1), static_cast<long long>(memBeforeRelease.privateDirtyKb),
                static_cast<long long>(memAfterRelease.privateDirtyKb),
                static_cast<long long>(memBeforeRelease.vmRssKb),
                static_cast<long long>(memAfterRelease.vmRssKb));
    std::fflush(stdout);

    conn.close();

    // ------------------------------------------------------------------------
    // 4. ImagePipeline encode + decode profiles
    // ------------------------------------------------------------------------
    struct ImageCase {
        const char* encLabel;
        const char* decLabel;
        QImage image;
        bool expectWhiteBg = false;
    };
    std::vector<ImageCase> imageCases = {
        {"img_enc_480x320_near_lossless", "img_dec_480x320_near_lossless", makeSmallUiImage(),
         false},
        {"img_enc_2560x1440_downscale_lossy", "img_dec_1280x720_lossy", makeLargePhotoImage(),
         false},
        {"img_enc_512x384_transparent_dark", "img_dec_512x384_transparent_dark",
         makeTransparentDarkImage(), true},
    };

    for (const ImageCase& ic : imageCases) {
        if (ic.expectWhiteBg && !ste::ImagePipeline::needsWhiteBackground(ic.image)) {
            std::fprintf(stderr, "ERROR: Expected needsWhiteBackground() == true for %s\n",
                         ic.encLabel);
            return 1;
        }
        // Warmup
        auto warmEnc = ste::ImagePipeline::processAndEncode(ic.image);
        if (!warmEnc.ok()) {
            std::fprintf(stderr, "ERROR: ImagePipeline::processAndEncode failed: %s\n",
                         warmEnc.error.toUtf8().constData());
            return 1;
        }
        auto warmDec = ste::ImagePipeline::decodeWebP(warmEnc.value->webpBlob);
        if (!warmDec.ok()) {
            std::fprintf(stderr, "ERROR: ImagePipeline::decodeWebP failed: %s\n",
                         warmDec.error.toUtf8().constData());
            return 1;
        }

        std::vector<double> encSamples;
        encSamples.reserve(static_cast<std::size_t>(imgEncodeIters));
        ste::EncodedImage lastEncoded;
        for (int i = 0; i < imgEncodeIters; ++i) {
            const auto t0 = SteadyClock::now();
            auto res = ste::ImagePipeline::processAndEncode(ic.image);
            const auto t1 = SteadyClock::now();
            if (!res.ok()) {
                std::fprintf(stderr, "ERROR: ImagePipeline::processAndEncode failed: %s\n",
                             res.error.toUtf8().constData());
                return 1;
            }
            lastEncoded = std::move(*res.value);
            encSamples.push_back(elapsedMs(t0, t1));
        }

        const qint64 rawRgbaBytes = static_cast<qint64>(ic.image.width()) * ic.image.height() * 4;
        const double ratio =
            static_cast<double>(rawRgbaBytes) /
            std::max<double>(1.0, static_cast<double>(lastEncoded.webpBlob.size()));
        printStatsRow(ic.encLabel, computeStats(encSamples), readProcMem(),
                      QStringLiteral("in=%1x%2 out=%3x%4 bytes=%5 (raw=%6, ratio=%7x)")
                          .arg(ic.image.width())
                          .arg(ic.image.height())
                          .arg(lastEncoded.width)
                          .arg(lastEncoded.height)
                          .arg(lastEncoded.webpBlob.size())
                          .arg(rawRgbaBytes)
                          .arg(ratio, 0, 'f', 1));

        std::vector<double> decSamples;
        decSamples.reserve(static_cast<std::size_t>(imgDecodeIters));
        for (int i = 0; i < imgDecodeIters; ++i) {
            const auto t0 = SteadyClock::now();
            auto res = ste::ImagePipeline::decodeWebP(lastEncoded.webpBlob);
            const auto t1 = SteadyClock::now();
            if (!res.ok() || res.value->width() != lastEncoded.width ||
                res.value->height() != lastEncoded.height) {
                std::fprintf(stderr, "ERROR: ImagePipeline::decodeWebP failed or size mismatch\n");
                return 1;
            }
            decSamples.push_back(elapsedMs(t0, t1));
        }
        printStatsRow(ic.decLabel, computeStats(decSamples), readProcMem(),
                      QStringLiteral("out=%1x%2").arg(lastEncoded.width).arg(lastEncoded.height));
    }

    // ------------------------------------------------------------------------
    // 5. Cold startup time (launch-to-ready MainWindow via child QProcess)
    // ------------------------------------------------------------------------
    const QString selfExe = QCoreApplication::applicationFilePath();
    std::vector<double> wallSamples;
    std::vector<double> internalSamples;
    wallSamples.reserve(static_cast<std::size_t>(startupIters));
    internalSamples.reserve(static_cast<std::size_t>(startupIters));
    for (int i = 0; i < startupIters; ++i) {
        QProcess proc;
        const auto t0 = SteadyClock::now();
        proc.start(selfExe, {QStringLiteral("--mode"), QStringLiteral("startup-probe")});
        if (!proc.waitForStarted(10'000) || !proc.waitForFinished(15'000)) {
            std::fprintf(stderr, "ERROR: startup-probe child process failed to run\n");
            return 1;
        }
        const auto t1 = SteadyClock::now();
        if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
            std::fprintf(stderr, "ERROR: startup-probe exited with code %d: %s\n", proc.exitCode(),
                         proc.readAllStandardError().constData());
            return 1;
        }
        wallSamples.push_back(elapsedMs(t0, t1));

        const QByteArray out = proc.readAllStandardOutput();
        const int idx = static_cast<int>(out.indexOf("ready_ms="));
        if (idx >= 0) {
            const QByteArray numStr = out.mid(idx + 9).trimmed().split('\n').first();
            bool ok = false;
            const double val = numStr.toDouble(&ok);
            if (ok) {
                internalSamples.push_back(val);
            }
        }
    }
    printStatsRow("startup_mainwindow_wall (offscreen)", computeStats(wallSamples), readProcMem(),
                  QStringLiteral("first_run=%1 ms").arg(wallSamples.front(), 0, 'f', 2));
    if (!internalSamples.empty()) {
        printStatsRow("startup_mainwindow_main (offscreen)", computeStats(internalSamples),
                      readProcMem(),
                      QStringLiteral("first_run=%1 ms").arg(internalSamples.front(), 0, 'f', 2));
    }

    return 0;
}

} // namespace

int main(int argc, char* argv[]) {
    const auto mainStart = SteadyClock::now();
    ste::configureProcessAllocator();

    QString mode = QStringLiteral("all");
    QString vaultPath;
    int idleSeconds = 120;
    bool quick = qEnvironmentVariableIntValue("STE_BENCH_QUICK") != 0;

    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == QStringLiteral("--mode") && i + 1 < argc) {
            mode = QString::fromLocal8Bit(argv[++i]);
        } else if (arg == QStringLiteral("--vault") && i + 1 < argc) {
            vaultPath = QString::fromLocal8Bit(argv[++i]);
        } else if (arg == QStringLiteral("--idle-seconds") && i + 1 < argc) {
            idleSeconds = std::max(1, QString::fromLocal8Bit(argv[++i]).toInt());
        } else if (arg == QStringLiteral("--quick")) {
            quick = true;
        }
    }

    QApplication app(argc, argv);
    std::setlocale(LC_NUMERIC, "C");

    if (mode == QStringLiteral("startup-probe")) {
        return runStartupProbe(mainStart);
    }
    if (mode == QStringLiteral("prepare-vault")) {
        if (vaultPath.isEmpty()) {
            std::fprintf(stderr, "ERROR: --vault <path> is required for prepare-vault mode.\n");
            return 1;
        }
        const VaultShape shape = quick ? VaultShape{5, 6, 6} : VaultShape{50, 10, 19};
        SeededVaultInfo info;
        if (!seedEncryptedVault(vaultPath, shape, info)) {
            return 1;
        }
        std::printf("[PREPARE_VAULT] path=%s nodes=%d size=%lld bytes elapsed=%.2f ms\n",
                    vaultPath.toUtf8().constData(), info.nodeCount,
                    static_cast<long long>(info.fileSizeBytes), info.seedElapsedMs);
        return 0;
    }
    if (mode == QStringLiteral("perf-workload")) {
        return runPerfWorkloadMode(vaultPath, quick);
    }
    if (mode == QStringLiteral("strace-idle")) {
        return runStraceIdleMode(vaultPath, idleSeconds);
    }
    if (mode == QStringLiteral("strace-autosave")) {
        return runStraceAutosaveMode(vaultPath);
    }
    return runFullBenchmarkSuite(quick, vaultPath);
}
