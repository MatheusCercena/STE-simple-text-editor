#include "persistence/DatabaseRepository.h"
#include "persistence/DatabaseRepository_Internal.h"

#include <QStringList>

#include <utility>

namespace ste {

namespace {

QString sanitizeFtsQuery(const QString& rawQuery) {
    const QString trimmed = rawQuery.trimmed();
    if (trimmed.isEmpty()) {
        return {};
    }

    const QStringList terms = trimmed.split(QChar::Space, Qt::SkipEmptyParts);
    QStringList quoted;
    quoted.reserve(terms.size());
    for (const QString& rawTerm : terms) {
        QString term;
        for (const QChar ch : rawTerm) {
            if (!ch.isSpace()) {
                if (ch == QLatin1Char('"')) {
                    term += QStringLiteral("\"\"");
                } else {
                    term += ch;
                }
            }
        }
        if (!term.isEmpty()) {
            quoted.push_back(QLatin1Char('"') + term + QLatin1Char('"'));
        }
    }
    return quoted.join(QLatin1Char(' '));
}

int countOccurrencesCaseInsensitive(const QString& haystack, const QString& needle) {
    if (haystack.isEmpty() || needle.isEmpty()) {
        return 0;
    }
    int count = 0;
    qsizetype pos = 0;
    while ((pos = haystack.indexOf(needle, pos, Qt::CaseInsensitive)) != -1) {
        ++count;
        pos += needle.size();
    }
    return count;
}

} // namespace

Result<std::vector<SearchHit>> DatabaseRepository::searchFts(const QString& query) {
    QString err;
    sqlite3* db = detail::requireOpenDb(m_conn, err);
    if (db == nullptr) {
        return {std::nullopt, err};
    }

    const QString ftsQuery = sanitizeFtsQuery(query);
    if (ftsQuery.isEmpty()) {
        return {std::vector<SearchHit>{}, {}};
    }

    auto stmtRes = detail::SqliteStmt::prepare(
        db,
        "SELECT nodes_fts.rowid, n.title, snippet(nodes_fts, -1, '', '', '...', 12), "
        "COALESCE(nc.content_plain, '') "
        "FROM nodes_fts "
        "JOIN nodes n ON n.id = nodes_fts.rowid "
        "LEFT JOIN node_contents nc ON nc.node_id = n.id "
        "WHERE nodes_fts MATCH ? AND n.is_deleted = 0 "
        "ORDER BY bm25(nodes_fts), n.id ASC;",
        "Failed to prepare FTS search query");
    if (!stmtRes.ok()) {
        return {std::nullopt, stmtRes.error};
    }

    detail::SqliteStmt& stmt = *stmtRes.value;
    if (!stmt.bindText(1, ftsQuery)) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to bind FTS search query")};
    }

    std::vector<SearchHit> hits;
    int rc = SQLITE_OK;
    while ((rc = stmt.step()) == SQLITE_ROW) {
        SearchHit hit;
        hit.nodeId = stmt.columnInt64(0);
        hit.title = stmt.columnText(1);
        hit.snippet = stmt.columnText(2);
        const QString plainText = stmt.columnText(3);
        const int bodyCount = countOccurrencesCaseInsensitive(plainText, query);
        hit.matchCount = (bodyCount > 0) ? bodyCount : 1;
        hits.push_back(std::move(hit));
    }

    if (rc != SQLITE_DONE) {
        return {std::nullopt, detail::makeSqliteError(db, "Failed to execute FTS search")};
    }
    return {std::move(hits), {}};
}

} // namespace ste
