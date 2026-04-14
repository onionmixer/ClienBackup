#include "repository/BrowseRepository.h"

#include "core/BackupStateResolver.h"

#include <QDateTime>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QVariant>

namespace {
QDateTime fromSqlDate(const QVariant &value)
{
    return QDateTime::fromString(value.toString(), Qt::ISODateWithMs);
}
}

BrowseRepository::BrowseRepository(const QString &connectionName, const QString &boardCd)
    : m_connectionName(connectionName)
    , m_boardCd(boardCd)
{
}

QList<BrowseRecord> BrowseRepository::browseRecords(const QString &typeFilter,
                                                    const QString &searchText,
                                                    const QString &jobStatusFilter,
                                                    const QString &sortOrder) const
{
    QList<BrowseRecord> records;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    const QString effectiveBackupStatusExpr = BackupStateResolver::effectiveBackupStatusExpr(QStringLiteral("s"),
                                                                                           QStringLiteral("qj"),
                                                                                           QStringLiteral("qj"),
                                                                                           QStringLiteral("qj"));
    const QString effectiveJobStatusExpr = BackupStateResolver::effectiveJobStatusExpr(QStringLiteral("s"),
                                                                                     QStringLiteral("qj"),
                                                                                     QStringLiteral("qj"),
                                                                                     QStringLiteral("qj"));
    const QString entityAuthorExpr = QStringLiteral(
        "CASE "
        "WHEN s.entity_type='article' THEN COALESCE(ar.author_display, s.author_display, '') "
        "WHEN s.entity_type='comment' THEN COALESCE(cr.author_display, s.author_display, '') "
        "ELSE COALESCE(s.author_display, '') "
        "END");
    const QString entityFetchedAtExpr = QStringLiteral(
        "CASE "
        "WHEN s.entity_type='article' THEN COALESCE(ar.fetched_at, s.fetched_at, '') "
        "WHEN s.entity_type='comment' THEN COALESCE(cr.fetched_at, s.fetched_at, '') "
        "ELSE COALESCE(s.fetched_at, '') "
        "END");
    const QString entityBodyTextExpr = QStringLiteral(
        "CASE "
        "WHEN s.entity_type='article' THEN COALESCE(ar.body_text, '') "
        "WHEN s.entity_type='comment' THEN COALESCE(cr.body_text, '') "
        "ELSE '' "
        "END");
    const QString entityLocalJsonPathExpr = QStringLiteral(
        "CASE "
        "WHEN s.entity_type='article' THEN COALESCE(ar.local_json_path, '') "
        "WHEN s.entity_type='comment' THEN COALESCE(cr.local_json_path, '') "
        "ELSE '' "
        "END");
    const QString entityLocalHtmlPathExpr = QStringLiteral(
        "CASE "
        "WHEN s.entity_type='article' THEN COALESCE(ar.local_html_path, '') "
        "WHEN s.entity_type='comment' THEN COALESCE(cr.local_html_path, '') "
        "ELSE '' "
        "END");
    const QString entityImageCountExpr = QStringLiteral(
        "CASE "
        "WHEN s.entity_type='article' THEN COALESCE(ar.image_count, 0) "
        "WHEN s.entity_type='comment' THEN COALESCE(cr.image_count, 0) "
        "ELSE 0 "
        "END");
    const QString entityMediaCountExpr = QStringLiteral(
        "CASE "
        "WHEN s.entity_type='comment' THEN COALESCE(cr.media_count, 0) "
        "ELSE 0 "
        "END");
    const QString entityCurrentRevisionExpr = QStringLiteral(
        "CASE "
        "WHEN s.entity_type='article' THEN COALESCE(ar.revision_no, 0) "
        "WHEN s.entity_type='comment' THEN COALESCE(cr.revision_no, 0) "
        "ELSE 0 "
        "END");
    const QString entityLatestRevisionExpr = QStringLiteral(
        "CASE "
        "WHEN s.entity_type='article' THEN COALESCE((SELECT MAX(ar2.revision_no) FROM article_revisions ar2 WHERE ar2.article_sn=s.article_sn), 0) "
        "WHEN s.entity_type='comment' THEN COALESCE((SELECT MAX(cr2.revision_no) FROM comment_revisions cr2 WHERE cr2.comment_sn=s.comment_sn), 0) "
        "ELSE 0 "
        "END");

    QString sql = QStringLiteral(
        "SELECT s.record_key, s.entity_type, s.board_cd, s.title, %3, s.article_sn, s.comment_sn, s.source_url, s.canonical_url, "
        "s.parser_version, %1, %2, COALESCE(aj.status, ''), COALESCE(cj.status, ''), s.timestamp_text, "
        "s.page_type, s.page_no, s.tombstone, s.missing_href, s.created_at, %11, "
        "MAX(COALESCE(aj.updated_at, ''), COALESCE(cj.updated_at, ''), COALESCE(qj.updated_at, ''), COALESCE(s.fetched_at, '')), "
        "%4, "
        "%5, %6, "
        "%7, %8, %9, %10 "
        "FROM seed_items s "
        "LEFT JOIN job_queue qj ON qj.job_type=s.entity_type AND qj.entity_key=s.record_key "
        "LEFT JOIN job_queue aj ON aj.job_type='article' AND aj.entity_key=s.record_key "
        "LEFT JOIN job_queue cj ON cj.job_type='comment' AND cj.entity_key=s.record_key "
        "LEFT JOIN article_revisions ar ON ar.article_sn=s.article_sn "
        "AND ar.revision_no=(SELECT MAX(ar2.revision_no) FROM article_revisions ar2 WHERE ar2.article_sn=s.article_sn) "
        "LEFT JOIN comment_revisions cr ON cr.comment_sn=s.comment_sn "
        "AND cr.revision_no=(SELECT MAX(cr2.revision_no) FROM comment_revisions cr2 WHERE cr2.comment_sn=s.comment_sn) "
        "WHERE s.board_cd=:board_cd "
        "AND (s.entity_type <> 'comment' OR s.page_type='thread_comments')")
        .arg(effectiveBackupStatusExpr,
             effectiveJobStatusExpr,
             entityAuthorExpr,
             entityBodyTextExpr,
             entityLocalJsonPathExpr,
             entityLocalHtmlPathExpr,
             entityImageCountExpr,
             entityMediaCountExpr,
             entityCurrentRevisionExpr,
             entityLatestRevisionExpr,
             entityFetchedAtExpr);

    if (typeFilter == QStringLiteral("article")) {
        sql += QStringLiteral(" AND entity_type='article'");
    } else if (typeFilter == QStringLiteral("comment")) {
        sql += QStringLiteral(" AND entity_type='comment' AND page_type='thread_comments'");
    }

    if (!searchText.trimmed().isEmpty()) {
        sql += QStringLiteral(" AND (title LIKE :search OR article_sn LIKE :search OR comment_sn LIKE :search)");
    }

    if (jobStatusFilter != QStringLiteral("all")) {
        sql += QStringLiteral(" AND %1 = :job_status").arg(effectiveJobStatusExpr);
    }

    if (sortOrder == QStringLiteral("created_asc")) {
        sql += QStringLiteral(" ORDER BY datetime(s.created_at) ASC, s.rowid ASC");
    } else if (sortOrder == QStringLiteral("updated_desc")) {
        sql += QStringLiteral(" ORDER BY datetime(MAX(COALESCE(aj.updated_at, ''), COALESCE(cj.updated_at, ''), COALESCE(qj.updated_at, ''), COALESCE(s.fetched_at, ''))) DESC, s.rowid DESC");
    } else if (sortOrder == QStringLiteral("status")) {
        sql += QStringLiteral(" ORDER BY %1, datetime(MAX(COALESCE(aj.updated_at, ''), COALESCE(cj.updated_at, ''), COALESCE(qj.updated_at, ''), COALESCE(s.fetched_at, ''))) DESC, s.rowid DESC")
                   .arg(effectiveJobStatusExpr);
    } else {
        sql += QStringLiteral(" ORDER BY datetime(s.created_at) DESC, s.rowid DESC");
    }

    QSqlQuery query(db);
    query.prepare(sql);
    query.bindValue(QStringLiteral(":board_cd"), m_boardCd);
    if (!searchText.trimmed().isEmpty()) {
        query.bindValue(QStringLiteral(":search"), QStringLiteral("%%1%").arg(searchText.trimmed()));
    }
    if (jobStatusFilter != QStringLiteral("all")) {
        query.bindValue(QStringLiteral(":job_status"), jobStatusFilter);
    }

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
        record.jobStatus = query.value(11).toString();
        record.articleJobStatus = query.value(12).toString();
        record.commentThreadJobStatus = query.value(13).toString();
        record.timestampText = query.value(14).toString();
        record.pageType = query.value(15).toString();
        record.pageNo = query.value(16).toInt();
        record.tombstone = query.value(17).toInt() != 0;
        record.missingHref = query.value(18).toInt() != 0;
        record.createdAt = fromSqlDate(query.value(19));
        record.fetchedAt = fromSqlDate(query.value(20));
        record.jobUpdatedAt = fromSqlDate(query.value(21));
        record.bodyText = query.value(22).toString();
        record.localJsonPath = query.value(23).toString();
        record.localHtmlPath = query.value(24).toString();
        record.imageCount = query.value(25).toInt();
        record.mediaCount = query.value(26).toInt();
        record.currentRevisionNo = query.value(27).toInt();
        record.latestRevisionNo = query.value(28).toInt();
        records.append(record);
    }

    return records;
}

QList<BrowseRecord> BrowseRepository::browseThreadCommentsByArticle(const QString &articleSn,
                                                                    const QString &sortOrder) const
{
    QList<BrowseRecord> records;
    if (articleSn.isEmpty()) {
        return records;
    }

    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    const QString effectiveBackupStatusExpr = BackupStateResolver::effectiveBackupStatusExpr(QStringLiteral("s"),
                                                                                           QStringLiteral("qj"),
                                                                                           QStringLiteral("qj"),
                                                                                           QStringLiteral("qj"));
    const QString effectiveJobStatusExpr = BackupStateResolver::effectiveJobStatusExpr(QStringLiteral("s"),
                                                                                     QStringLiteral("qj"),
                                                                                     QStringLiteral("qj"),
                                                                                     QStringLiteral("qj"));

    QString sql = QStringLiteral(
        "SELECT s.record_key, s.entity_type, s.board_cd, s.title, COALESCE(cr.author_display, s.author_display, ''), s.article_sn, s.comment_sn, s.source_url, s.canonical_url, "
        "s.parser_version, %1, %2, '', '', s.timestamp_text, "
        "s.page_type, s.page_no, s.tombstone, s.missing_href, s.created_at, COALESCE(cr.fetched_at, s.fetched_at, ''), "
        "COALESCE(qj.updated_at, s.fetched_at, ''), "
        "COALESCE(cr.body_text, ''), "
        "COALESCE(cr.local_json_path, ''), COALESCE(cr.local_html_path, ''), "
        "COALESCE(cr.image_count, 0), COALESCE(cr.media_count, 0), COALESCE(cr.revision_no, 0), "
        "COALESCE((SELECT MAX(cr2.revision_no) FROM comment_revisions cr2 WHERE cr2.comment_sn=s.comment_sn), 0) "
        "FROM seed_items s "
        "LEFT JOIN job_queue qj ON qj.job_type='comment' AND qj.entity_key=s.record_key "
        "LEFT JOIN comment_revisions cr ON cr.comment_sn=s.comment_sn "
        "AND cr.revision_no=(SELECT MAX(cr2.revision_no) FROM comment_revisions cr2 WHERE cr2.comment_sn=s.comment_sn) "
        "WHERE s.board_cd=:board_cd "
        "AND s.entity_type='comment' "
        "AND s.page_type='thread_comments' "
        "AND s.article_sn=:article_sn")
        .arg(effectiveBackupStatusExpr, effectiveJobStatusExpr);

    if (sortOrder == QStringLiteral("created_desc")) {
        sql += QStringLiteral(
            " ORDER BY datetime(COALESCE(cr.created_at, s.created_at, '')) DESC, "
            "CAST(COALESCE(NULLIF(s.comment_sn, ''), '0') AS INTEGER) DESC, s.rowid DESC");
    } else {
        sql += QStringLiteral(
            " ORDER BY datetime(COALESCE(cr.created_at, s.created_at, '')) ASC, "
            "CAST(COALESCE(NULLIF(s.comment_sn, ''), '0') AS INTEGER) ASC, s.rowid ASC");
    }

    QSqlQuery query(db);
    query.prepare(sql);
    query.bindValue(QStringLiteral(":board_cd"), m_boardCd);
    query.bindValue(QStringLiteral(":article_sn"), articleSn);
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
        record.jobStatus = query.value(11).toString();
        record.articleJobStatus = query.value(12).toString();
        record.commentThreadJobStatus = query.value(13).toString();
        record.timestampText = query.value(14).toString();
        record.pageType = query.value(15).toString();
        record.pageNo = query.value(16).toInt();
        record.tombstone = query.value(17).toInt() != 0;
        record.missingHref = query.value(18).toInt() != 0;
        record.createdAt = fromSqlDate(query.value(19));
        record.fetchedAt = fromSqlDate(query.value(20));
        record.jobUpdatedAt = fromSqlDate(query.value(21));
        record.bodyText = query.value(22).toString();
        record.localJsonPath = query.value(23).toString();
        record.localHtmlPath = query.value(24).toString();
        record.imageCount = query.value(25).toInt();
        record.mediaCount = query.value(26).toInt();
        record.currentRevisionNo = query.value(27).toInt();
        record.latestRevisionNo = query.value(28).toInt();
        records.append(record);
    }

    return records;
}

BrowseRecord BrowseRepository::browseRecord(const QString &recordKey, int revisionNo) const
{
    BrowseRecord record;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery seedQuery(db);
    seedQuery.prepare(QStringLiteral(
        "SELECT entity_type, article_sn, comment_sn FROM seed_items WHERE record_key=:record_key"));
    seedQuery.bindValue(QStringLiteral(":record_key"), recordKey);
    if (!seedQuery.exec() || !seedQuery.next()) {
        return record;
    }

    const QString entityType = seedQuery.value(0).toString();
    const QString articleSn = seedQuery.value(1).toString();
    const QString commentSn = seedQuery.value(2).toString();

    QSqlQuery query(db);
    const QString effectiveBackupStatusExpr = BackupStateResolver::effectiveBackupStatusExpr();
    const QString effectiveJobStatusExpr = BackupStateResolver::effectiveJobStatusExpr();
    const QString entityAuthorExpr = QStringLiteral(
        "CASE "
        "WHEN s.entity_type='article' THEN COALESCE(ar.author_display, s.author_display, '') "
        "WHEN s.entity_type='comment' THEN COALESCE(cr.author_display, s.author_display, '') "
        "ELSE COALESCE(s.author_display, '') "
        "END");
    const QString entityFetchedAtExpr = QStringLiteral(
        "CASE "
        "WHEN s.entity_type='article' THEN COALESCE(ar.fetched_at, s.fetched_at, '') "
        "WHEN s.entity_type='comment' THEN COALESCE(cr.fetched_at, s.fetched_at, '') "
        "ELSE COALESCE(s.fetched_at, '') "
        "END");
    const QString entityBodyTextExpr = QStringLiteral(
        "CASE "
        "WHEN s.entity_type='article' THEN COALESCE(ar.body_text, '') "
        "WHEN s.entity_type='comment' THEN COALESCE(cr.body_text, '') "
        "ELSE '' "
        "END");
    const QString entityLocalJsonPathExpr = QStringLiteral(
        "CASE "
        "WHEN s.entity_type='article' THEN COALESCE(ar.local_json_path, '') "
        "WHEN s.entity_type='comment' THEN COALESCE(cr.local_json_path, '') "
        "ELSE '' "
        "END");
    const QString entityLocalHtmlPathExpr = QStringLiteral(
        "CASE "
        "WHEN s.entity_type='article' THEN COALESCE(ar.local_html_path, '') "
        "WHEN s.entity_type='comment' THEN COALESCE(cr.local_html_path, '') "
        "ELSE '' "
        "END");
    const QString entityImageCountExpr = QStringLiteral(
        "CASE "
        "WHEN s.entity_type='article' THEN COALESCE(ar.image_count, 0) "
        "WHEN s.entity_type='comment' THEN COALESCE(cr.image_count, 0) "
        "ELSE 0 "
        "END");
    const QString entityMediaCountExpr = QStringLiteral(
        "CASE "
        "WHEN s.entity_type='comment' THEN COALESCE(cr.media_count, 0) "
        "ELSE 0 "
        "END");
    const QString entityCurrentRevisionExpr = QStringLiteral(
        "CASE "
        "WHEN s.entity_type='article' THEN COALESCE(ar.revision_no, 0) "
        "WHEN s.entity_type='comment' THEN COALESCE(cr.revision_no, 0) "
        "ELSE 0 "
        "END");

    QString sql = QStringLiteral(
        "SELECT s.record_key, s.entity_type, s.board_cd, s.title, %3, s.article_sn, s.comment_sn, s.source_url, s.canonical_url, "
        "s.parser_version, %1, %2, COALESCE(aj.status, ''), COALESCE(cj.status, ''), s.timestamp_text, s.page_type, s.page_no, s.tombstone, s.missing_href, s.created_at, %10, "
        "MAX(COALESCE(aj.updated_at, ''), COALESCE(cj.updated_at, ''), COALESCE(qj.updated_at, ''), COALESCE(s.fetched_at, '')), "
        "%4, "
        "%5, %6, "
        "%7, %8, %9, "
        "COALESCE((SELECT MAX(ar2.revision_no) FROM article_revisions ar2 WHERE ar2.article_sn=s.article_sn), "
        "         (SELECT MAX(cr2.revision_no) FROM comment_revisions cr2 WHERE cr2.comment_sn=s.comment_sn), 0) "
        "FROM seed_items s "
        "LEFT JOIN job_queue qj ON qj.job_type=s.entity_type AND qj.entity_key=s.record_key "
        "LEFT JOIN job_queue aj ON aj.job_type='article' AND aj.entity_key=s.record_key "
        "LEFT JOIN job_queue cj ON cj.job_type='comment' AND cj.entity_key=s.record_key "
        "LEFT JOIN article_revisions ar ON ar.article_sn=s.article_sn "
        "LEFT JOIN comment_revisions cr ON cr.comment_sn=s.comment_sn "
        "WHERE s.record_key=:record_key")
        .arg(effectiveBackupStatusExpr,
             effectiveJobStatusExpr,
             entityAuthorExpr,
             entityBodyTextExpr,
             entityLocalJsonPathExpr,
             entityLocalHtmlPathExpr,
             entityImageCountExpr,
             entityMediaCountExpr,
             entityCurrentRevisionExpr,
             entityFetchedAtExpr);

    if (entityType == QStringLiteral("article")) {
        if (revisionNo > 0) {
            sql += QStringLiteral(" AND ar.revision_no=:revision_no");
        } else {
            sql += QStringLiteral(" AND ar.revision_no=(SELECT MAX(ar2.revision_no) FROM article_revisions ar2 WHERE ar2.article_sn=s.article_sn)");
        }
    } else if (entityType == QStringLiteral("comment")) {
        if (revisionNo > 0) {
            sql += QStringLiteral(" AND cr.revision_no=:revision_no");
        } else {
            sql += QStringLiteral(" AND cr.revision_no=(SELECT MAX(cr2.revision_no) FROM comment_revisions cr2 WHERE cr2.comment_sn=s.comment_sn)");
        }
    }

    query.prepare(sql);
    query.bindValue(QStringLiteral(":record_key"), recordKey);
    if (revisionNo > 0) {
        query.bindValue(QStringLiteral(":revision_no"), revisionNo);
    }

    if (!query.exec() || !query.next()) {
        record.recordKey = recordKey;
        record.entityType = entityType;
        record.articleSn = articleSn;
        record.commentSn = commentSn;
        record.latestRevisionNo = 0;
        return record;
    }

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
    record.jobStatus = query.value(11).toString();
    record.articleJobStatus = query.value(12).toString();
    record.commentThreadJobStatus = query.value(13).toString();
    record.timestampText = query.value(14).toString();
    record.pageType = query.value(15).toString();
    record.pageNo = query.value(16).toInt();
    record.tombstone = query.value(17).toInt() != 0;
    record.missingHref = query.value(18).toInt() != 0;
    record.createdAt = fromSqlDate(query.value(19));
    record.fetchedAt = fromSqlDate(query.value(20));
    record.jobUpdatedAt = fromSqlDate(query.value(21));
    record.bodyText = query.value(22).toString();
    record.localJsonPath = query.value(23).toString();
    record.localHtmlPath = query.value(24).toString();
    record.imageCount = query.value(25).toInt();
    record.mediaCount = query.value(26).toInt();
    record.currentRevisionNo = query.value(27).toInt();
    record.latestRevisionNo = query.value(28).toInt();
    return record;
}

QList<int> BrowseRepository::revisionNumbers(const QString &recordKey) const
{
    QList<int> revisions;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery seedQuery(db);
    seedQuery.prepare(QStringLiteral(
        "SELECT entity_type, article_sn, comment_sn FROM seed_items WHERE record_key=:record_key"));
    seedQuery.bindValue(QStringLiteral(":record_key"), recordKey);
    if (!seedQuery.exec() || !seedQuery.next()) {
        return revisions;
    }

    const QString entityType = seedQuery.value(0).toString();
    const QString articleSn = seedQuery.value(1).toString();
    const QString commentSn = seedQuery.value(2).toString();

    QSqlQuery query(db);
    if (entityType == QStringLiteral("article")) {
        query.prepare(QStringLiteral(
            "SELECT revision_no FROM article_revisions WHERE article_sn=:article_sn ORDER BY revision_no DESC"));
        query.bindValue(QStringLiteral(":article_sn"), articleSn);
    } else {
        query.prepare(QStringLiteral(
            "SELECT revision_no FROM comment_revisions WHERE comment_sn=:comment_sn ORDER BY revision_no DESC"));
        query.bindValue(QStringLiteral(":comment_sn"), commentSn);
    }

    if (!query.exec()) {
        return revisions;
    }

    while (query.next()) {
        revisions.append(query.value(0).toInt());
    }
    return revisions;
}
