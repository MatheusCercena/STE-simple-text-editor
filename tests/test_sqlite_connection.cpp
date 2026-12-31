#include "persistence/SqlCipherHeader.h"
#include "persistence/SqliteConnection.h"
#include "utils/SecureBuffer.h"

#include <QByteArray>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest/QtTest>

namespace {

ste::SecureBuffer makePassphrase(std::string_view text) {
    ste::SecureBuffer buf;
    buf.assign(text);
    return buf;
}

QString querySingleText(sqlite3* db, const char* sql) {
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK || stmt == nullptr) {
        return {};
    }
    QString result;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* text = sqlite3_column_text(stmt, 0);
        if (text != nullptr) {
            result = QString::fromUtf8(reinterpret_cast<const char*>(text));
        }
    }
    sqlite3_finalize(stmt);
    return result;
}

int querySingleInt(sqlite3* db, const char* sql) {
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK || stmt == nullptr) {
        return -1;
    }
    int result = -1;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        result = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return result;
}

bool execSql(sqlite3* db, const char* sql) {
    return sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
}

} // namespace

class SqliteConnectionTest : public QObject {
    Q_OBJECT

private slots:
    void rejectsEmptyPathOrPassphrase();
    void openCreatesEncryptedDbAndAppliesMandatoryPragmas();
    void databaseOnDiskIsEncrypted();
    void reopenWithCorrectAndWrongPassphrase();
    void rekeyChangesPassphrase();
    void openUnencryptedCreatesPlaintextDbAndDetectsEncryption();
    void integrityChecksCheckpointAndReleaseMemory();
};

void SqliteConnectionTest::rejectsEmptyPathOrPassphrase() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    ste::SqliteConnection conn;

    auto key = makePassphrase("valid-passphrase");
    auto emptyPathRes = conn.open(QStringLiteral("   "), key);
    QVERIFY(!emptyPathRes.ok());
    QVERIFY(!emptyPathRes.error.isEmpty());
    QVERIFY(!conn.isOpen());
    QCOMPARE(conn.raw(), nullptr);

    ste::SecureBuffer emptyKey;
    const QString dbPath = tempDir.filePath(QStringLiteral("empty_key.db"));
    auto emptyKeyRes = conn.open(dbPath, emptyKey);
    QVERIFY(!emptyKeyRes.ok());
    QVERIFY(!emptyKeyRes.error.isEmpty());
    QVERIFY(!conn.isOpen());
    QCOMPARE(conn.raw(), nullptr);
}

void SqliteConnectionTest::openCreatesEncryptedDbAndAppliesMandatoryPragmas() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString dbPath = tempDir.filePath(QStringLiteral("pragmas.db"));

    ste::SqliteConnection conn;
    auto key = makePassphrase("strong-secret-key-123");
    auto res = conn.open(dbPath, key);
    QVERIFY2(res.ok(), qPrintable(res.error));
    QVERIFY(*res.value);
    QVERIFY(conn.isOpen());
    QVERIFY(conn.raw() != nullptr);
    QVERIFY(key.view().empty());

    QVERIFY(!querySingleText(conn.raw(), "PRAGMA cipher_version;").isEmpty());
    QCOMPARE(querySingleInt(conn.raw(), "PRAGMA page_size;"), 4096);
    QCOMPARE(querySingleText(conn.raw(), "PRAGMA journal_mode;").toLower(), QStringLiteral("wal"));
    QCOMPARE(querySingleInt(conn.raw(), "PRAGMA synchronous;"), 1);
    QCOMPARE(querySingleInt(conn.raw(), "PRAGMA foreign_keys;"), 1);
    QCOMPARE(querySingleInt(conn.raw(), "PRAGMA secure_delete;"), 1);
    QCOMPARE(querySingleInt(conn.raw(), "PRAGMA busy_timeout;"), 3000);
}

void SqliteConnectionTest::databaseOnDiskIsEncrypted() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString dbPath = tempDir.filePath(QStringLiteral("encrypted.db"));

    {
        ste::SqliteConnection conn;
        auto key = makePassphrase("encryption-verification-pass");
        auto openRes = conn.open(dbPath, key);
        QVERIFY2(openRes.ok(), qPrintable(openRes.error));

        QVERIFY(execSql(conn.raw(), "CREATE TABLE secrets (id INTEGER PRIMARY KEY, body TEXT);"));
        QVERIFY(
            execSql(conn.raw(),
                    "INSERT INTO secrets (body) VALUES ('TOP_SECRET_MARKER_9F3A7B2C_PLAINTEXT');"));

        auto cpRes = conn.checkpointTruncate();
        QVERIFY2(cpRes.ok(), qPrintable(cpRes.error));
        conn.close();
    }

    QFile dbFile(dbPath);
    QVERIFY(dbFile.open(QIODevice::ReadOnly));
    const QByteArray rawBytes = dbFile.readAll();
    QVERIFY(rawBytes.size() >= 4096);
    QVERIFY(!rawBytes.contains("TOP_SECRET_MARKER_9F3A7B2C_PLAINTEXT"));
    QVERIFY(!rawBytes.contains("SQLite format 3"));
}

void SqliteConnectionTest::reopenWithCorrectAndWrongPassphrase() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString dbPath = tempDir.filePath(QStringLiteral("reopen.db"));

    {
        ste::SqliteConnection conn;
        auto key = makePassphrase("correct-passphrase");
        auto openRes = conn.open(dbPath, key);
        QVERIFY2(openRes.ok(), qPrintable(openRes.error));
        QVERIFY(execSql(conn.raw(), "CREATE TABLE notes (title TEXT);"));
        QVERIFY(execSql(conn.raw(), "INSERT INTO notes (title) VALUES ('hello-encrypted');"));
    }

    {
        ste::SqliteConnection conn;
        auto wrongKey = makePassphrase("wrong-passphrase");
        auto wrongRes = conn.open(dbPath, wrongKey);
        QVERIFY(!wrongRes.ok());
        QVERIFY(!wrongRes.error.isEmpty());
        QVERIFY(!conn.isOpen());
        QCOMPARE(conn.raw(), nullptr);
    }

    {
        ste::SqliteConnection conn;
        auto rightKey = makePassphrase("correct-passphrase");
        auto rightRes = conn.open(dbPath, rightKey);
        QVERIFY2(rightRes.ok(), qPrintable(rightRes.error));
        QVERIFY(conn.isOpen());
        QCOMPARE(querySingleText(conn.raw(), "SELECT title FROM notes;"),
                 QStringLiteral("hello-encrypted"));
    }
}

void SqliteConnectionTest::rekeyChangesPassphrase() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString dbPath = tempDir.filePath(QStringLiteral("rekey.db"));

    {
        ste::SqliteConnection conn;
        auto oldKey = makePassphrase("initial-passphrase");
        auto openRes = conn.open(dbPath, oldKey);
        QVERIFY2(openRes.ok(), qPrintable(openRes.error));

        QVERIFY(execSql(conn.raw(), "CREATE TABLE kv (v TEXT);"));
        QVERIFY(execSql(conn.raw(), "INSERT INTO kv (v) VALUES ('persisted-after-rekey');"));

        auto newKey = makePassphrase("rotated-passphrase-2026");
        auto rekeyRes = conn.rekey(newKey);
        QVERIFY2(rekeyRes.ok(), qPrintable(rekeyRes.error));
        QVERIFY(*rekeyRes.value);
        QVERIFY(newKey.view().empty());
        conn.close();
    }

    {
        ste::SqliteConnection conn;
        auto oldKey = makePassphrase("initial-passphrase");
        auto oldRes = conn.open(dbPath, oldKey);
        QVERIFY(!oldRes.ok());
        QVERIFY(!conn.isOpen());
    }

    {
        ste::SqliteConnection conn;
        auto newKey = makePassphrase("rotated-passphrase-2026");
        auto newRes = conn.open(dbPath, newKey);
        QVERIFY2(newRes.ok(), qPrintable(newRes.error));
        QCOMPARE(querySingleText(conn.raw(), "SELECT v FROM kv;"),
                 QStringLiteral("persisted-after-rekey"));
    }
}

void SqliteConnectionTest::openUnencryptedCreatesPlaintextDbAndDetectsEncryption() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString plainPath = tempDir.filePath(QStringLiteral("plain.db"));
    const QString encPath = tempDir.filePath(QStringLiteral("enc.db"));

    {
        ste::SqliteConnection conn;
        const auto openRes = conn.openUnencrypted(plainPath);
        QVERIFY2(openRes.ok(), qPrintable(openRes.error));
        QVERIFY(conn.isOpen());
        QVERIFY(!conn.isEncrypted());
        QCOMPARE(querySingleInt(conn.raw(), "PRAGMA page_size;"), 4096);
        QCOMPARE(querySingleText(conn.raw(), "PRAGMA journal_mode;").toLower(),
                 QStringLiteral("wal"));
        QVERIFY(execSql(conn.raw(), "CREATE TABLE notes (title TEXT);"));
        QVERIFY(execSql(conn.raw(), "INSERT INTO notes (title) VALUES ('hello-plaintext');"));
        QVERIFY(conn.checkpointTruncate().ok());
        conn.close();
    }

    QVERIFY(!ste::SqliteConnection::isEncryptedDatabaseFile(plainPath));
    {
        QFile f(plainPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(f.read(16).startsWith("SQLite format 3"));
    }

    {
        ste::SqliteConnection conn;
        auto key = makePassphrase("enc-pass-1234");
        QVERIFY(conn.open(encPath, key).ok());
        QVERIFY(conn.isEncrypted());
        QVERIFY(execSql(conn.raw(), "CREATE TABLE notes (title TEXT);"));
        QVERIFY(conn.checkpointTruncate().ok());
        conn.close();
    }

    QVERIFY(ste::SqliteConnection::isEncryptedDatabaseFile(encPath));
    {
        ste::SqliteConnection conn;
        QVERIFY(!conn.openUnencrypted(encPath).ok());
        QVERIFY(!conn.isOpen());
    }
}

void SqliteConnectionTest::integrityChecksCheckpointAndReleaseMemory() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString dbPath = tempDir.filePath(QStringLiteral("checks.db"));

    ste::SqliteConnection conn;

    // Safe behavior on closed connection
    QVERIFY(!conn.isOpen());
    QVERIFY(!conn.runQuickCheck().ok());
    QVERIFY(!conn.runIntegrityCheck().ok());
    QVERIFY(!conn.checkpointTruncate().ok());
    auto unusedKey = makePassphrase("unused");
    QVERIFY(!conn.rekey(unusedKey).ok());
    conn.releaseMemory();
    QCOMPARE(conn.cacheUsedBytes(), std::int64_t{0});
    conn.close();

    // Behavior on open connection
    auto key = makePassphrase("checks-passphrase");
    auto openRes = conn.open(dbPath, key);
    QVERIFY2(openRes.ok(), qPrintable(openRes.error));
    QVERIFY(execSql(conn.raw(), "CREATE TABLE items (id INTEGER PRIMARY KEY, name TEXT);"));
    QVERIFY(execSql(conn.raw(), "BEGIN TRANSACTION;"));
    for (int i = 0; i < 64; ++i) {
        const QByteArray sql =
            QByteArray("INSERT INTO items (name) VALUES ('") + QByteArray(1500, 'x') + "');";
        QVERIFY(execSql(conn.raw(), sql.constData()));
    }
    QVERIFY(execSql(conn.raw(), "COMMIT;"));
    QCOMPARE(querySingleInt(conn.raw(), "SELECT count(*) FROM items;"), 64);

    auto quickRes = conn.runQuickCheck();
    QVERIFY2(quickRes.ok(), qPrintable(quickRes.error));
    QVERIFY(*quickRes.value);

    auto integrityRes = conn.runIntegrityCheck();
    QVERIFY2(integrityRes.ok(), qPrintable(integrityRes.error));
    QVERIFY(*integrityRes.value);

    auto cpRes = conn.checkpointTruncate();
    QVERIFY2(cpRes.ok(), qPrintable(cpRes.error));
    QVERIFY(*cpRes.value);

    const std::int64_t cacheBeforeRelease = conn.cacheUsedBytes();
    QVERIFY2(cacheBeforeRelease > 0, "Expected non-zero SQLite pager cache usage before release");

    conn.releaseMemory();
    QVERIFY(conn.isOpen());
    const std::int64_t cacheAfterRelease = conn.cacheUsedBytes();
    QVERIFY2(cacheAfterRelease < cacheBeforeRelease,
             qPrintable(QStringLiteral("Expected pager cache to shrink after releaseMemory(): "
                                       "before=%1 after=%2")
                            .arg(cacheBeforeRelease)
                            .arg(cacheAfterRelease)));

    conn.close();
    QVERIFY(!conn.isOpen());
    QCOMPARE(conn.raw(), nullptr);
    QCOMPARE(conn.cacheUsedBytes(), std::int64_t{0});
    conn.close();
}

QTEST_GUILESS_MAIN(SqliteConnectionTest)
#include "test_sqlite_connection.moc"
