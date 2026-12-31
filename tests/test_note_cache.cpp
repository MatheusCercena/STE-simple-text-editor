#include "services/NoteCache.h"

#include <QTest>

namespace {

ste::NodeContent makeContent(ste::NodeId id, int htmlLen, int plainLen) {
    ste::NodeContent content;
    content.nodeId = id;
    content.html = QString(htmlLen, QLatin1Char('a'));
    content.plainText = QString(plainLen, QLatin1Char('b'));
    return content;
}

} // namespace

class TestNoteCache : public QObject {
    Q_OBJECT

private slots:
    void defaultLimits() {
        ste::NoteCache cache;
        QCOMPARE(cache.maxBytes(), std::size_t{15 * 1024 * 1024});
        QCOMPARE(cache.maxPages(), std::size_t{10});
        QCOMPARE(cache.size(), std::size_t{0});
        QCOMPARE(cache.totalBytes(), std::size_t{0});
        QVERIFY(!cache.get(1).has_value());
    }

    void putAndGetUpdatesRecency() {
        ste::NoteCache cache(1024 * 1024, 3);
        cache.put(makeContent(1, 10, 5));
        cache.put(makeContent(2, 10, 5));
        cache.put(makeContent(3, 10, 5));

        // Access node 1 so node 2 becomes the least recently used.
        auto fetched = cache.get(1);
        QVERIFY(fetched.has_value());
        QCOMPARE(fetched->nodeId, ste::NodeId{1});

        cache.put(makeContent(4, 10, 5));
        QCOMPARE(cache.size(), std::size_t{3});
        QVERIFY(cache.contains(1));
        QVERIFY(!cache.contains(2));
        QVERIFY(cache.contains(3));
        QVERIFY(cache.contains(4));
    }

    void evictsByPageCount() {
        ste::NoteCache cache; // default 10 pages, 15 MB
        for (ste::NodeId id = 1; id <= 12; ++id) {
            cache.put(makeContent(id, 16, 8));
        }

        QCOMPARE(cache.size(), std::size_t{10});
        QVERIFY(!cache.contains(1));
        QVERIFY(!cache.contains(2));
        for (ste::NodeId id = 3; id <= 12; ++id) {
            QVERIFY(cache.contains(id));
        }
    }

    void evictsByByteBudget() {
        // UTF-8 storage: each ASCII entry is (100 + 100) = 200 bytes.
        ste::NoteCache cache(500, 10);
        cache.put(makeContent(1, 100, 100));
        cache.put(makeContent(2, 100, 100));
        QCOMPARE(cache.size(), std::size_t{2});
        QCOMPARE(cache.totalBytes(), std::size_t{400});

        // Third entry would bring total to 600 > 500, so node 1 must be evicted.
        cache.put(makeContent(3, 100, 100));
        QCOMPARE(cache.size(), std::size_t{2});
        QCOMPARE(cache.totalBytes(), std::size_t{400});
        QVERIFY(!cache.contains(1));
        QVERIFY(cache.contains(2));
        QVERIFY(cache.contains(3));
    }

    void updateExistingReplacesContentAndRecency() {
        ste::NoteCache cache(1024 * 1024, 2);
        cache.put(makeContent(1, 10, 10));
        cache.put(makeContent(2, 10, 10));

        // Update node 1 with new UTF-8 multibyte content and size; it becomes MRU.
        ste::NodeContent updated{1, QStringLiteral("<p>atualiza\u00E7\u00E3o \U0001F512</p>"),
                                 QStringLiteral("atualiza\u00E7\u00E3o \U0001F512")};
        cache.put(updated);

        const std::size_t expectedBytes = ste::NoteCache::estimateBytes(updated) +
                                          ste::NoteCache::estimateBytes(makeContent(2, 10, 10));
        QCOMPARE(cache.size(), std::size_t{2});
        QCOMPARE(cache.totalBytes(), expectedBytes);

        // Inserting node 3 should evict node 2 (LRU), keeping updated node 1.
        cache.put(makeContent(3, 5, 5));
        QVERIFY(cache.contains(1));
        QVERIFY(!cache.contains(2));
        QVERIFY(cache.contains(3));

        auto fetched = cache.get(1);
        QVERIFY(fetched.has_value());
        QCOMPARE(fetched->html, updated.html);
        QCOMPARE(fetched->plainText, updated.plainText);
    }

    void oversizedPageIsNotCachedAndInvalidatesStaleEntry() {
        ste::NoteCache cache(250, 10);
        cache.put(makeContent(1, 50, 50)); // 100 bytes UTF-8
        QVERIFY(cache.contains(1));
        QCOMPARE(cache.totalBytes(), std::size_t{100});

        // 200 + 200 ASCII chars = 400 bytes > 250 byte cap.
        cache.put(makeContent(1, 200, 200));
        QVERIFY(!cache.contains(1));
        QCOMPARE(cache.size(), std::size_t{0});
        QCOMPARE(cache.totalBytes(), std::size_t{0});
    }

    void invalidateAndClear() {
        ste::NoteCache cache;
        cache.put(makeContent(1, 20, 10)); // 30 bytes UTF-8
        cache.put(makeContent(2, 30, 20)); // 50 bytes UTF-8
        QCOMPARE(cache.size(), std::size_t{2});
        QCOMPARE(cache.totalBytes(), std::size_t{80});

        cache.invalidate(999); // no-op
        QCOMPARE(cache.size(), std::size_t{2});

        cache.invalidate(1);
        QVERIFY(!cache.contains(1));
        QVERIFY(cache.contains(2));
        QCOMPARE(cache.size(), std::size_t{1});
        QCOMPARE(cache.totalBytes(), std::size_t{50});

        cache.clear();
        QCOMPARE(cache.size(), std::size_t{0});
        QCOMPARE(cache.totalBytes(), std::size_t{0});
        QVERIFY(!cache.contains(2));
    }
};

QTEST_MAIN(TestNoteCache)
#include "test_note_cache.moc"
