#include "utils/SecureBuffer.h"

#include <QtTest/QtTest>

#include <algorithm>
#include <string_view>

class TestSecureBuffer final : public QObject {
    Q_OBJECT

private slots:
    void defaultConstructedIsEmpty() {
        ste::SecureBuffer buf;
        QVERIFY(buf.view().empty());
        QCOMPARE(buf.view().size(), std::size_t{0});
    }

    void assignAndView() {
        ste::SecureBuffer buf(32);
        buf.assign("correct-horse-battery-staple");

        const auto span = buf.view();
        const std::string_view text(span.data(), span.size());
        QCOMPARE(text, std::string_view("correct-horse-battery-staple"));
    }

    void clearEmptiesViewAndWipesStorage() {
        ste::SecureBuffer buf(64);
        buf.assign("top-secret-passphrase");

        const auto before = buf.view();
        const char* const dataPtr = before.data();
        const std::size_t prevLen = before.size();
        QCOMPARE(prevLen, std::size_t{21});

        buf.clear();

        QVERIFY(buf.view().empty());
        // Buffer kept its preallocated storage; verify bytes were zeroed in place.
        const bool allZero =
            std::all_of(dataPtr, dataPtr + prevLen, [](char c) { return c == '\0'; });
        QVERIFY(allZero);
    }

    void overwriteShorterAndLonger() {
        ste::SecureBuffer buf(16);
        buf.assign("initial-secret-value");
        QCOMPARE(std::string_view(buf.view().data(), buf.view().size()),
                 std::string_view("initial-secret-value"));

        const char* const dataPtr = buf.view().data();
        const std::size_t longLen = buf.view().size();

        buf.assign("short");
        QCOMPARE(std::string_view(buf.view().data(), buf.view().size()), std::string_view("short"));
        // Tail bytes beyond the shorter secret must have been wiped.
        const bool tailZero =
            std::all_of(dataPtr + 5, dataPtr + longLen, [](char c) { return c == '\0'; });
        QVERIFY(tailZero);

        const std::string longSecret(128, 'X');
        buf.assign(longSecret);
        QCOMPARE(std::string_view(buf.view().data(), buf.view().size()),
                 std::string_view(longSecret));
    }

    void moveSemanticsLeaveSourceEmpty() {
        ste::SecureBuffer source;
        source.assign("movable-secret");

        ste::SecureBuffer movedCtor(std::move(source));
        QVERIFY(source.view().empty());
        QCOMPARE(std::string_view(movedCtor.view().data(), movedCtor.view().size()),
                 std::string_view("movable-secret"));

        ste::SecureBuffer movedAssign;
        movedAssign.assign("previous-secret");
        movedAssign = std::move(movedCtor);

        QVERIFY(movedCtor.view().empty());
        QCOMPARE(std::string_view(movedAssign.view().data(), movedAssign.view().size()),
                 std::string_view("movable-secret"));
    }
};

QTEST_GUILESS_MAIN(TestSecureBuffer)
#include "test_secure_buffer.moc"
