#include "persistence/SqlCipherHeader.h"
#include "services/HunspellHeader.h"

#include <QByteArrayView>
#include <QFile>
#include <QObject>
#include <QTemporaryDir>
#include <QtTest>

#include <openssl/crypto.h>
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

    void libwebpLinked() { QVERIFY(WebPGetEncoderVersion() != 0); }

    void libhunspellLinked() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const QString affPath = tmpDir.filePath(QStringLiteral("empty.aff"));
        const QString dicPath = tmpDir.filePath(QStringLiteral("empty.dic"));
        {
            QFile aff(affPath);
            QVERIFY(aff.open(QIODevice::WriteOnly));
            aff.write("SET UTF-8\n");
            QFile dic(dicPath);
            QVERIFY(dic.open(QIODevice::WriteOnly));
            dic.write("1\nhello\n");
        }
        const QByteArray affBytes = affPath.toUtf8();
        const QByteArray dicBytes = dicPath.toUtf8();
        Hunspell spell(affBytes.constData(), dicBytes.constData());
        const std::string encoding = spell.get_dic_encoding();
        QVERIFY(!encoding.empty());
        QVERIFY(spell.spell(std::string("hello")));
    }
};

QTEST_GUILESS_MAIN(SmokeTest);
#include "test_smoke.moc"
