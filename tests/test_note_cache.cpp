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
        // Each entry: (100 + 100) * 2 bytes = 400 bytes.
        ste::NoteCache cache(1000, 10);
        cache.put(makeContent(1, 100, 100));
        cache.put(makeContent(2, 100, 100));
        QCOMPARE(cache.size(), std::size_t{2});
        QCOMPARE(cache.totalBytes(), std::size_t{800});

        // Third entry would bring total to 1200 > 1000, so node 1 must be evicted.
        cache.put(makeContent(3, 100, 100));
        QCOMPARE(cache.size(), std::size_t{2});
        QCOMPARE(cache.totalBytes(), std::size_t{800});
        QVERIFY(!cache.contains(1));
        QVERIFY(cache.contains(2));
        QVERIFY(cache.contains(3));
    }

    void updateExistingReplacesContentAndRecency() {
        ste::NoteCache cache(1024 * 1024, 2);
        cache.put(makeContent(1, 10, 10));
        cache.put(makeContent(2, 10, 10));

        // Update node 1 with new content and size; it becomes MRU.
        ste::NodeContent updated{1, QStringLiteral("<p>updated</p>"), QStringLiteral("updated")};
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
        QCOMPARE(fetched->html, QStringLiteral("<p>updated</p>"));
        QCOMPARE(fetched->plainText, QStringLiteral("updated"));
    }

    void oversizedPageIsNotCachedAndInvalidatesStaleEntry() {
        ste::NoteCache cache(500, 10);
        cache.put(makeContent(1, 50, 50)); // 200 bytes
        QVERIFY(cache.contains(1));
        QCOMPARE(cache.totalBytes(), std::size_t{200});

        // 200 + 200 chars = 800 bytes > 500 byte cap.
        cache.put(makeContent(1, 200, 200));
        QVERIFY(!cache.contains(1));
        QCOMPARE(cache.size(), std::size_t{0});
        QCOMPARE(cache.totalBytes(), std::size_t{0});
    }

    void invalidateAndClear() {
        ste::NoteCache cache;
        cache.put(makeContent(1, 20, 10)); // 60 bytes
        cache.put(makeContent(2, 30, 20)); // 100 bytes
        QCOMPARE(cache.size(), std::size_t{2});
        QCOMPARE(cache.totalBytes(), std::size_t{160});

        cache.invalidate(999); // no-op
        QCOMPARE(cache.size(), std::size_t{2});

        cache.invalidate(1);
        QVERIFY(!cache.contains(1));
        QVERIFY(cache.contains(2));
        QCOMPARE(cache.size(), std::size_t{1});
        QCOMPARE(cache.totalBytes(), std::size_t{100});

        cache.clear();
        QCOMPARE(cache.size(), std::size_t{0});
        QCOMPARE(cache.totalBytes(), std::size_t{0});
        QVERIFY(!cache.contains(2));
    }
};

QTEST_MAIN(TestNoteCache)
#include "test_note_cache.moc"
