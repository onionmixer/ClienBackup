#include "repository/SeedRepository.h"

#include "core/RecordKey.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlQuery>

namespace {
QDateTime fromSqlDate(const QVariant &value)
{
    return QDateTime::fromString(value.toString(), Qt::ISODateWithMs);
}
}

SeedRepository::SeedRepository(const QString &connectionName, const QString &boardCd)
    : m_connectionName(connectionName)
    , m_boardCd(boardCd)
{
}

bool SeedRepository::setSeedStatus(const QString &recordKey, const QString &statusText) const
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare(QStringLiteral(
        "UPDATE seed_items SET status_text=:status_text, fetched_at=:updated_at "
        "WHERE record_key=:record_key"));
    query.bindValue(QStringLiteral(":status_text"), statusText);
    query.bindValue(QStringLiteral(":updated_at"), QDateTime::currentDateTime().toString(Qt::ISODateWithMs));
    query.bindValue(QStringLiteral(":record_key"), recordKey);
    return query.exec();
}

bool SeedRepository::upsertSeedPage(const SeedPageSnapshot &snapshot) const
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    if (!db.transaction()) {
        return false;
    }

    const QString entityType = snapshot.type == SeedPageType::Articles ? QStringLiteral("article")
                                                                       : QStringLiteral("comment");
    const QString pageType = toString(snapshot.type);
    const QString fetchedAt = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);

    QSqlQuery query(db);
    query.prepare(QStringLiteral(
        "INSERT INTO seed_items ("
        "record_key, entity_type, page_type, page_no, board_cd, article_sn, comment_sn, title, author_display, "
        "source_url, canonical_url, status_text, timestamp_text, created_at, fetched_at, parser_version, tombstone, missing_href"
        ") VALUES ("
        ":record_key, :entity_type, :page_type, :page_no, :board_cd, :article_sn, :comment_sn, :title, :author_display, "
        ":source_url, :canonical_url, :status_text, :timestamp_text, :created_at, :fetched_at, :parser_version, :tombstone, :missing_href"
        ") "
        "ON CONFLICT(record_key) DO UPDATE SET "
        "entity_type=excluded.entity_type, page_type=excluded.page_type, page_no=excluded.page_no, "
        "board_cd=excluded.board_cd, article_sn=excluded.article_sn, comment_sn=excluded.comment_sn, "
        "title=excluded.title, author_display=excluded.author_display, source_url=excluded.source_url, canonical_url=excluded.canonical_url, "
        "status_text=excluded.status_text, timestamp_text=excluded.timestamp_text, created_at=excluded.created_at, "
        "fetched_at=excluded.fetched_at, parser_version=excluded.parser_version, "
        "tombstone=excluded.tombstone, missing_href=excluded.missing_href"));

    for (const SeedRowRecord &row : snapshot.entries) {
        if (!m_boardCd.isEmpty() && row.boardCd != m_boardCd) {
            continue;
        }
        const QString recordKey = RecordKey::fromSeedRow(row);
        query.bindValue(QStringLiteral(":record_key"), recordKey);
        query.bindValue(QStringLiteral(":entity_type"), entityType);
        query.bindValue(QStringLiteral(":page_type"), pageType);
        query.bindValue(QStringLiteral(":page_no"), snapshot.pageNo);
        query.bindValue(QStringLiteral(":board_cd"), row.boardCd);
        query.bindValue(QStringLiteral(":article_sn"), row.articleSn);
        query.bindValue(QStringLiteral(":comment_sn"), row.commentSn);
        query.bindValue(QStringLiteral(":title"), row.title);
        query.bindValue(QStringLiteral(":author_display"), row.authorDisplay);
        query.bindValue(QStringLiteral(":source_url"), row.sourceUrl);
        query.bindValue(QStringLiteral(":canonical_url"), row.canonicalUrl);
        query.bindValue(QStringLiteral(":status_text"),
                        row.tombstone ? QStringLiteral("tombstone")
                                      : (row.missingHref ? QStringLiteral("missing_href") : QStringLiteral("seeded")));
        query.bindValue(QStringLiteral(":timestamp_text"), row.timestampText);
        query.bindValue(QStringLiteral(":created_at"), row.createdAt.isValid() ? row.createdAt.toString(Qt::ISODateWithMs) : QString());
        query.bindValue(QStringLiteral(":fetched_at"), fetchedAt);
        query.bindValue(QStringLiteral(":parser_version"), snapshot.parserVersion);
        query.bindValue(QStringLiteral(":tombstone"), row.tombstone ? 1 : 0);
        query.bindValue(QStringLiteral(":missing_href"), row.missingHref ? 1 : 0);

        if (!query.exec()) {
            db.rollback();
            return false;
        }

        QJsonObject payload;
        payload.insert(QStringLiteral("board_cd"), row.boardCd);
        payload.insert(QStringLiteral("article_sn"), row.articleSn);
        payload.insert(QStringLiteral("comment_sn"), row.commentSn);
        payload.insert(QStringLiteral("author_display"), row.authorDisplay);
        payload.insert(QStringLiteral("source_url"), row.sourceUrl);
        payload.insert(QStringLiteral("canonical_url"), row.canonicalUrl);
        payload.insert(QStringLiteral("timestamp_text"), row.timestampText);

        QSqlQuery jobQuery(db);
        jobQuery.prepare(QStringLiteral(
            "INSERT INTO job_queue (job_type, status, entity_key, payload_json, created_at, updated_at) "
            "VALUES (:job_type, :status, :entity_key, :payload_json, :created_at, :updated_at) "
            "ON CONFLICT(job_type, entity_key) DO UPDATE SET "
            "payload_json=excluded.payload_json, updated_at=excluded.updated_at"));
        jobQuery.bindValue(QStringLiteral(":job_type"), entityType);
        jobQuery.bindValue(QStringLiteral(":status"), QStringLiteral("queued"));
        jobQuery.bindValue(QStringLiteral(":entity_key"), recordKey);
        jobQuery.bindValue(QStringLiteral(":payload_json"), QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact)));
        jobQuery.bindValue(QStringLiteral(":created_at"), fetchedAt);
        jobQuery.bindValue(QStringLiteral(":updated_at"), fetchedAt);
        if (!jobQuery.exec()) {
            db.rollback();
            return false;
        }

        if (snapshot.type == SeedPageType::Articles && !row.articleSn.isEmpty()) {
            QJsonObject commentPayload;
            commentPayload.insert(QStringLiteral("board_cd"), row.boardCd);
            commentPayload.insert(QStringLiteral("article_sn"), row.articleSn);
            commentPayload.insert(QStringLiteral("author_display"), row.authorDisplay);
            commentPayload.insert(QStringLiteral("source_url"), row.sourceUrl);
            commentPayload.insert(QStringLiteral("canonical_url"), row.canonicalUrl);
            commentPayload.insert(QStringLiteral("timestamp_text"), row.timestampText);

            QSqlQuery commentJobQuery(db);
            commentJobQuery.prepare(QStringLiteral(
                "INSERT INTO job_queue (job_type, status, entity_key, payload_json, created_at, updated_at) "
                "VALUES (:job_type, :status, :entity_key, :payload_json, :created_at, :updated_at) "
                "ON CONFLICT(job_type, entity_key) DO UPDATE SET "
                "status=CASE WHEN job_queue.status IN ('done','failed','tombstone','skipped') THEN job_queue.status ELSE excluded.status END, "
                "payload_json=CASE WHEN job_queue.status IN ('done','failed','tombstone','skipped') THEN job_queue.payload_json ELSE excluded.payload_json END, "
                "updated_at=excluded.updated_at"));
            commentJobQuery.bindValue(QStringLiteral(":job_type"), QStringLiteral("comment"));
            commentJobQuery.bindValue(QStringLiteral(":status"), QStringLiteral("queued"));
            commentJobQuery.bindValue(QStringLiteral(":entity_key"), recordKey);
            commentJobQuery.bindValue(QStringLiteral(":payload_json"), QString::fromUtf8(QJsonDocument(commentPayload).toJson(QJsonDocument::Compact)));
            commentJobQuery.bindValue(QStringLiteral(":created_at"), fetchedAt);
            commentJobQuery.bindValue(QStringLiteral(":updated_at"), fetchedAt);
            if (!commentJobQuery.exec()) {
                db.rollback();
                return false;
            }
        }
    }

    return db.commit();
}


QList<BrowseRecord> SeedRepository::articleSeedRecords(bool onlyPending) const
{
    QList<BrowseRecord> records;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QString sql = QStringLiteral(
        "SELECT s.record_key, s.entity_type, s.board_cd, s.title, s.author_display, s.article_sn, s.comment_sn, s.source_url, s.canonical_url, "
        "s.parser_version, s.status_text, s.timestamp_text, s.page_type, s.page_no, s.tombstone, s.missing_href, "
        "s.created_at, s.fetched_at, "
        "COALESCE((SELECT MAX(ar.revision_no) FROM article_revisions ar WHERE ar.article_sn=s.article_sn), 0) AS latest_revision_no "
        "FROM seed_items s "
        "LEFT JOIN job_queue jq ON jq.job_type='article' AND jq.entity_key=s.record_key "
        "WHERE s.entity_type='article' AND COALESCE(s.article_sn, '') <> '' "
        "AND s.board_cd=:board_cd");

    if (onlyPending) {
        sql += QStringLiteral(
            " AND COALESCE((SELECT MAX(ar.revision_no) FROM article_revisions ar WHERE ar.article_sn=s.article_sn), 0) = 0 "
            "AND COALESCE(jq.status, 'queued') IN ('queued','running','retry_wait')");
    }

    sql += QStringLiteral(" ORDER BY datetime(s.created_at) ASC, s.rowid ASC");

    QSqlQuery query(db);
    query.prepare(sql);
    query.bindValue(QStringLiteral(":board_cd"), m_boardCd);
    if (!query.exec()) {
        return records;
    }

    while (query.next()) {
        BrowseRecord record;
        record.recordKey = query.value(0).toString();
        record.entityType = query.value(1).toString();
        record.boardCd = query.value(2).toString();
        record.title = query.value(3).toString();
        record.authorDisplay = query.value(4).toString();
        record.articleSn = query.value(5).toString();
        record.commentSn = query.value(6).toString();
        record.sourceUrl = query.value(7).toString();
        record.canonicalUrl = query.value(8).toString();
        record.parserVersion = query.value(9).toString();
        record.statusText = query.value(10).toString();
        record.timestampText = query.value(11).toString();
        record.pageType = query.value(12).toString();
        record.pageNo = query.value(13).toInt();
        record.tombstone = query.value(14).toInt() != 0;
        record.missingHref = query.value(15).toInt() != 0;
        record.createdAt = fromSqlDate(query.value(16));
        record.fetchedAt = fromSqlDate(query.value(17));
        record.latestRevisionNo = query.value(18).toInt();
        records.append(record);
    }

    return records;
}

QList<BrowseRecord> SeedRepository::commentSourceArticleRecords(bool onlyPending) const
{
    QList<BrowseRecord> records;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QString sql = QStringLiteral(
        "SELECT s.record_key, s.entity_type, s.board_cd, s.title, s.author_display, s.article_sn, s.comment_sn, s.source_url, s.canonical_url, "
        "s.parser_version, s.status_text, s.timestamp_text, s.page_type, s.page_no, s.tombstone, s.missing_href, "
        "s.created_at, s.fetched_at, "
        "COALESCE((SELECT MAX(ar.revision_no) FROM article_revisions ar WHERE ar.article_sn=s.article_sn), 0) AS latest_revision_no, "
        "COALESCE((SELECT ar.comment_count_expected FROM article_revisions ar WHERE ar.article_sn=s.article_sn ORDER BY ar.revision_no DESC LIMIT 1), -1) AS comment_count_expected "
        "FROM seed_items s "
        "LEFT JOIN job_queue jq ON jq.job_type='comment' AND jq.entity_key=s.record_key "
        "WHERE s.entity_type='article' AND COALESCE(s.article_sn, '') <> '' "
        "AND s.board_cd=:board_cd");

    if (onlyPending) {
        sql += QStringLiteral(
            " AND COALESCE(jq.status, 'queued') IN ('queued','running','retry_wait')");
    }

    sql += QStringLiteral(" ORDER BY datetime(s.created_at) ASC, s.rowid ASC");

    QSqlQuery query(db);
    query.prepare(sql);
    query.bindValue(QStringLiteral(":board_cd"), m_boardCd);
    if (!query.exec()) {
        return records;
    }

    while (query.next()) {
        BrowseRecord record;
        record.recordKey = query.value(0).toString();
        record.entityType = query.value(1).toString();
        record.boardCd = query.value(2).toString();
        record.title = query.value(3).toString();
        record.authorDisplay = query.value(4).toString();
        record.articleSn = query.value(5).toString();
        record.commentSn = query.value(6).toString();
        record.sourceUrl = query.value(7).toString();
        record.canonicalUrl = query.value(8).toString();
        record.parserVersion = query.value(9).toString();
        record.statusText = query.value(10).toString();
        record.timestampText = query.value(11).toString();
        record.pageType = query.value(12).toString();
        record.pageNo = query.value(13).toInt();
        record.tombstone = query.value(14).toInt() != 0;
        record.missingHref = query.value(15).toInt() != 0;
        record.createdAt = fromSqlDate(query.value(16));
        record.fetchedAt = fromSqlDate(query.value(17));
        record.latestRevisionNo = query.value(18).toInt();
        record.commentCountExpected = query.value(19).toInt();
        records.append(record);
    }

    return records;
}
