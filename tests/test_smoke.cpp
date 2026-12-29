#include <QByteArrayView>
#include <QObject>
#include <QtTest>

#include <hunspell/hunspell.hxx>
#include <openssl/crypto.h>
#include <sqlcipher/sqlite3.h>
#include <webp/encode.h>

#include <array>
#include <memory>

namespace {

struct SqliteCloser {
    void operator()(sqlite3* handle) const noexcept {
        if (handle != nullptr) {
            sqlite3_close_v2(handle);
        }
    }
};

} // namespace

class SmokeTest : public QObject {
    Q_OBJECT

private slots:
    void qtCoreLinked() {
        const char* version = qVersion();
        QVERIFY(version != nullptr);
        QVERIFY(!QByteArrayView(version).isEmpty());
    }

    void sqlcipherLinked() {
        const char* version = sqlite3_libversion();
        QVERIFY(version != nullptr);
        QVERIFY(!QByteArrayView(version).isEmpty());

        sqlite3* rawDb = nullptr;
        const int rc = sqlite3_open(":memory:", &rawDb);
        const std::unique_ptr<sqlite3, SqliteCloser> db(rawDb);
        QCOMPARE(rc, SQLITE_OK);
        QVERIFY(db != nullptr);
    }

    void opensslCryptoLinked() {
        std::array<unsigned char, 32> buffer{};
        buffer.fill(0xAB);
        OPENSSL_cleanse(buffer.data(), buffer.size());

        for (const unsigned char byte : buffer) {
            QCOMPARE(byte, static_cast<unsigned char>(0));
        }
    }

    void libwebpLinked() {
        QVERIFY(WebPGetEncoderVersion() != 0);
    }

    void libhunspellLinked() {
        Hunspell spell("/dev/null", "/dev/null");
        const std::string encoding = spell.get_dic_encoding();
        Q_UNUSED(encoding);
    }
};

QTEST_GUILESS_MAIN(SmokeTest);
#include "test_smoke.moc"
