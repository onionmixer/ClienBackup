#include "repository/RevisionRepository.h"

#include "core/RecordKey.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QVariant>

RevisionRepository::RevisionRepository(const QString &connectionName, const QString &backupRoot)
    : m_connectionName(connectionName)
    , m_backupRoot(backupRoot)
{
}

QString RevisionRepository::articleRevisionDir(const QString &articleSn, int revisionNo) const
{
    return m_backupRoot + QStringLiteral("/articles/%1/rev_%2")
                              .arg(articleSn)
                              .arg(revisionNo, 4, 10, QChar('0'));
}

QString RevisionRepository::articleJsonPath(const QString &articleSn, int revisionNo) const
{
    return articleRevisionDir(articleSn, revisionNo) + QStringLiteral("/article.json");
}

QString RevisionRepository::articleHtmlPath(const QString &articleSn, int revisionNo) const
{
    return articleRevisionDir(articleSn, revisionNo) + QStringLiteral("/article_local.html");
}

QString RevisionRepository::commentRevisionDir(const QString &commentSn, int revisionNo) const
{
    return m_backupRoot + QStringLiteral("/comments/%1/rev_%2")
                              .arg(commentSn)
                              .arg(revisionNo, 4, 10, QChar('0'));
}

QString RevisionRepository::commentJsonPath(const QString &commentSn, int revisionNo) const
{
    return commentRevisionDir(commentSn, revisionNo) + QStringLiteral("/comment.json");
}

QString RevisionRepository::commentHtmlPath(const QString &commentSn, int revisionNo) const
{
    return commentRevisionDir(commentSn, revisionNo) + QStringLiteral("/comment_local.html");
}

int RevisionRepository::nextCommentRevisionNo(const QString &commentSn) const
{
    if (commentSn.isEmpty()) {
        return 1;
    }

    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT COALESCE(MAX(revision_no), 0) + 1 FROM comment_revisions WHERE comment_sn=:comment_sn"));
    query.bindValue(QStringLiteral(":comment_sn"), commentSn);
    if (!query.exec() || !query.next()) {
        return 1;
    }
    return qMax(1, query.value(0).toInt());
}

bool RevisionRepository::saveArticleRevision(const ArticleDetailRecord &detail, int *revisionNo, int preferredRevisionNo) const
{
    if (detail.articleSn.isEmpty()) {
        return false;
    }

    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    if (!db.transaction()) {
        return false;
    }

    QSqlQuery query(db);
    int nextRevision = preferredRevisionNo;
    if (nextRevision <= 0) {
        query.prepare(QStringLiteral("SELECT COALESCE(MAX(revision_no), 0) + 1 FROM article_revisions WHERE article_sn=:article_sn"));
        query.bindValue(QStringLiteral(":article_sn"), detail.articleSn);
        if (!query.exec() || !query.next()) {
            db.rollback();
            return false;
        }
        nextRevision = query.value(0).toInt();
    }
    const QString revDir = articleRevisionDir(detail.articleSn, nextRevision);
    if (!QDir().mkpath(revDir)) {
        db.rollback();
        return false;
    }

    QJsonArray imageArray;
    QString bodyTextWithTokens = detail.bodyText;
    for (const ArticleImageRecord &image : detail.images) {
        QJsonObject imageJson;
        imageJson.insert(QStringLiteral("token"), image.token);
        imageJson.insert(QStringLiteral("original_url"), image.originalUrl);
        imageJson.insert(QStringLiteral("canonical_url"), image.canonicalUrl);
        imageJson.insert(QStringLiteral("local_relative_path"), image.localRelativePath);
        imageJson.insert(QStringLiteral("local_file_path"), image.localFilePath);
        imageJson.insert(QStringLiteral("content_type"), image.contentType);
        imageArray.append(imageJson);
        if (!bodyTextWithTokens.contains(image.token)) {
            const QString mappedValue = image.localRelativePath.isEmpty() ? image.canonicalUrl : image.localRelativePath;
            bodyTextWithTokens += QStringLiteral("\n%1 %2").arg(image.token, mappedValue);
        }
    }

    const QString jsonPath = articleJsonPath(detail.articleSn, nextRevision);
    const QString htmlPath = articleHtmlPath(detail.articleSn, nextRevision);
    const QString effectiveTitle = detail.title.isEmpty()
        ? (detail.tombstone ? QStringLiteral("삭제/접근불가 게시글") : QStringLiteral("untitled article"))
        : detail.title;
    const QString effectiveBodyText = bodyTextWithTokens.isEmpty() && detail.tombstone
        ? QStringLiteral("[TOMBSTONE] %1").arg(detail.tombstoneReason)
        : bodyTextWithTokens;
    const QString effectiveBodyHtml = detail.bodyHtml.isEmpty() && detail.tombstone
        ? QStringLiteral("<div class=\"tombstone_notice\">%1</div>").arg(detail.tombstoneReason.toHtmlEscaped())
        : detail.bodyHtml;

    QJsonObject root;
    root.insert(QStringLiteral("article_sn"), detail.articleSn);
    root.insert(QStringLiteral("board_cd"), detail.boardCd);
    root.insert(QStringLiteral("title"), effectiveTitle);
    root.insert(QStringLiteral("author_display"), detail.authorDisplay);
    root.insert(QStringLiteral("source_url"), detail.sourceUrl);
    root.insert(QStringLiteral("canonical_url"), detail.canonicalUrl);
    root.insert(QStringLiteral("parser_version"), detail.parserVersion);
    root.insert(QStringLiteral("created_at"), detail.createdAt.isValid() ? detail.createdAt.toString(Qt::ISODateWithMs) : QString());
    root.insert(QStringLiteral("created_at_text"), detail.createdAtText);
    root.insert(QStringLiteral("fetched_at"), detail.fetchedAt.toString(Qt::ISODateWithMs));
    root.insert(QStringLiteral("body_text"), effectiveBodyText);
    root.insert(QStringLiteral("body_html"), effectiveBodyHtml);
    root.insert(QStringLiteral("images"), imageArray);
    root.insert(QStringLiteral("comment_count_expected"), detail.commentCountExpected >= 0 ? QJsonValue(detail.commentCountExpected) : QJsonValue());
    root.insert(QStringLiteral("detail_comment_rows_observed"), detail.detailCommentRowsObserved >= 0 ? QJsonValue(detail.detailCommentRowsObserved) : QJsonValue());
    root.insert(QStringLiteral("tombstone"), detail.tombstone);
    root.insert(QStringLiteral("tombstone_reason"), detail.tombstoneReason);

    QSaveFile jsonFile(jsonPath);
    if (!jsonFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        db.rollback();
        return false;
    }
    jsonFile.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!jsonFile.commit()) {
        db.rollback();
        return false;
    }

    QString localizedBodyHtml = effectiveBodyHtml;
    for (const ArticleImageRecord &image : detail.images) {
        if (!image.localRelativePath.isEmpty()) {
            localizedBodyHtml.replace(image.originalUrl, image.localRelativePath);
            localizedBodyHtml.replace(image.canonicalUrl, image.localRelativePath);
        }
    }

    const QString tombstoneHtml = detail.tombstone
        ? QStringLiteral("<p style=\"padding:8px 12px; background:#fff4e5; border:1px solid #f5c26b; border-radius:8px;\">"
                         "이 항목은 tombstone 으로 저장되었습니다. %1</p>").arg(detail.tombstoneReason.toHtmlEscaped())
        : QString();
    const QString localHtml = QStringLiteral(
        "<html><head><meta charset=\"utf-8\"><title>%1</title></head>"
        "<body><h1>%1</h1><p>작성일시: %2</p>%4<div>%3</div></body></html>")
                                  .arg(effectiveTitle.toHtmlEscaped(),
                                       detail.createdAtText.toHtmlEscaped(),
                                       localizedBodyHtml,
                                       tombstoneHtml);
    QSaveFile htmlFile(htmlPath);
    if (!htmlFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        db.rollback();
        return false;
    }
    htmlFile.write(localHtml.toUtf8());
    if (!htmlFile.commit()) {
        db.rollback();
        return false;
    }

    query.prepare(QStringLiteral(
        "INSERT INTO article_revisions ("
        "article_sn, revision_no, board_cd, title, author_display, source_url, canonical_url, created_at, created_at_text, fetched_at, "
        "parser_version, body_text, local_json_path, local_html_path, image_count, comment_count_expected, detail_comment_rows_observed"
        ") VALUES ("
        ":article_sn, :revision_no, :board_cd, :title, :author_display, :source_url, :canonical_url, :created_at, :created_at_text, :fetched_at, "
        ":parser_version, :body_text, :local_json_path, :local_html_path, :image_count, :comment_count_expected, :detail_comment_rows_observed"
        ")"));
    query.bindValue(QStringLiteral(":article_sn"), detail.articleSn);
    query.bindValue(QStringLiteral(":revision_no"), nextRevision);
    query.bindValue(QStringLiteral(":board_cd"), detail.boardCd);
    query.bindValue(QStringLiteral(":title"), effectiveTitle);
    query.bindValue(QStringLiteral(":author_display"), detail.authorDisplay);
    query.bindValue(QStringLiteral(":source_url"), detail.sourceUrl);
    query.bindValue(QStringLiteral(":canonical_url"), detail.canonicalUrl);
    query.bindValue(QStringLiteral(":created_at"), detail.createdAt.isValid() ? detail.createdAt.toString(Qt::ISODateWithMs) : QString());
    query.bindValue(QStringLiteral(":created_at_text"), detail.createdAtText);
    query.bindValue(QStringLiteral(":fetched_at"), detail.fetchedAt.toString(Qt::ISODateWithMs));
    query.bindValue(QStringLiteral(":parser_version"), detail.parserVersion);
    query.bindValue(QStringLiteral(":body_text"), effectiveBodyText);
    query.bindValue(QStringLiteral(":local_json_path"), jsonPath);
    query.bindValue(QStringLiteral(":local_html_path"), htmlPath);
    query.bindValue(QStringLiteral(":image_count"), detail.images.size());
    if (detail.commentCountExpected >= 0) {
        query.bindValue(QStringLiteral(":comment_count_expected"), detail.commentCountExpected);
    } else {
        query.bindValue(QStringLiteral(":comment_count_expected"), QVariant(QVariant::Int));
    }
    if (detail.detailCommentRowsObserved >= 0) {
        query.bindValue(QStringLiteral(":detail_comment_rows_observed"), detail.detailCommentRowsObserved);
    } else {
        query.bindValue(QStringLiteral(":detail_comment_rows_observed"), QVariant(QVariant::Int));
    }
    if (!query.exec()) {
        db.rollback();
        return false;
    }

    query.prepare(QStringLiteral("UPDATE seed_items SET status_text=:status_text WHERE article_sn=:article_sn AND entity_type='article'"));
    query.bindValue(QStringLiteral(":status_text"), detail.tombstone ? QStringLiteral("tombstone") : QStringLiteral("backed_up"));
    query.bindValue(QStringLiteral(":article_sn"), detail.articleSn);
    if (!query.exec()) {
        db.rollback();
        return false;
    }

    query.prepare(QStringLiteral(
        "UPDATE job_queue SET status=:status, updated_at=:updated_at "
        "WHERE job_type='article' AND entity_key=:entity_key"));
    query.bindValue(QStringLiteral(":status"), detail.tombstone ? QStringLiteral("tombstone") : QStringLiteral("done"));
    query.bindValue(QStringLiteral(":updated_at"), detail.fetchedAt.toString(Qt::ISODateWithMs));
    query.bindValue(QStringLiteral(":entity_key"), RecordKey::article(detail.articleSn));
    if (!query.exec()) {
        db.rollback();
        return false;
    }

    const bool committed = db.commit();
    if (committed && revisionNo != nullptr) {
        *revisionNo = nextRevision;
    }
    return committed;
}

bool RevisionRepository::saveCommentRevision(const CommentDetailRecord &detail, int *revisionNo) const
{
    if (detail.commentSn.isEmpty()) {
        return false;
    }

    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    if (!db.transaction()) {
        return false;
    }

    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT COALESCE(MAX(revision_no), 0) + 1 FROM comment_revisions WHERE comment_sn=:comment_sn"));
    query.bindValue(QStringLiteral(":comment_sn"), detail.commentSn);
    if (!query.exec() || !query.next()) {
        db.rollback();
        return false;
    }

    const int nextRevision = query.value(0).toInt();
    const QString revDir = commentRevisionDir(detail.commentSn, nextRevision);
    if (!QDir().mkpath(revDir)) {
        db.rollback();
        return false;
    }

    const QString jsonPath = commentJsonPath(detail.commentSn, nextRevision);
    const QString htmlPath = commentHtmlPath(detail.commentSn, nextRevision);
    QJsonArray imageArray;
    QJsonArray mediaArray;
    QString bodyTextWithTokens = detail.bodyText;
    for (const ArticleImageRecord &image : detail.images) {
        QJsonObject imageJson;
        imageJson.insert(QStringLiteral("token"), image.token);
        imageJson.insert(QStringLiteral("original_url"), image.originalUrl);
        imageJson.insert(QStringLiteral("canonical_url"), image.canonicalUrl);
        imageJson.insert(QStringLiteral("local_relative_path"), image.localRelativePath);
        imageJson.insert(QStringLiteral("local_file_path"), image.localFilePath);
        imageJson.insert(QStringLiteral("content_type"), image.contentType);
        imageArray.append(imageJson);
        if (!bodyTextWithTokens.contains(image.token)) {
            const QString mappedValue = image.localRelativePath.isEmpty() ? image.canonicalUrl : image.localRelativePath;
            bodyTextWithTokens += QStringLiteral("\n%1 %2").arg(image.token, mappedValue);
        }
    }
    for (const CommentMediaRecord &media : detail.media) {
        QJsonObject mediaJson;
        mediaJson.insert(QStringLiteral("token"), media.token);
        mediaJson.insert(QStringLiteral("media_kind"), media.mediaKind);
        mediaJson.insert(QStringLiteral("original_url"), media.originalUrl);
        mediaJson.insert(QStringLiteral("canonical_url"), media.canonicalUrl);
        mediaJson.insert(QStringLiteral("local_relative_path"), media.localRelativePath);
        mediaJson.insert(QStringLiteral("local_file_path"), media.localFilePath);
        mediaJson.insert(QStringLiteral("content_type"), media.contentType);
        mediaJson.insert(QStringLiteral("alternate_url"), media.alternateUrl);
        mediaJson.insert(QStringLiteral("alternate_canonical_url"), media.alternateCanonicalUrl);
        mediaJson.insert(QStringLiteral("alternate_local_relative_path"), media.alternateLocalRelativePath);
        mediaJson.insert(QStringLiteral("alternate_local_file_path"), media.alternateLocalFilePath);
        mediaJson.insert(QStringLiteral("alternate_content_type"), media.alternateContentType);
        mediaJson.insert(QStringLiteral("poster_url"), media.posterUrl);
        mediaJson.insert(QStringLiteral("poster_canonical_url"), media.posterCanonicalUrl);
        mediaJson.insert(QStringLiteral("poster_local_relative_path"), media.posterLocalRelativePath);
        mediaJson.insert(QStringLiteral("poster_local_file_path"), media.posterLocalFilePath);
        mediaJson.insert(QStringLiteral("poster_content_type"), media.posterContentType);
        mediaArray.append(mediaJson);
        if (!bodyTextWithTokens.contains(media.token)) {
            QStringList mappedValues;
            if (!media.localRelativePath.isEmpty()) {
                mappedValues.append(media.localRelativePath);
            } else if (!media.canonicalUrl.isEmpty()) {
                mappedValues.append(media.canonicalUrl);
            }
            if (!media.alternateLocalRelativePath.isEmpty()) {
                mappedValues.append(QStringLiteral("alt=%1").arg(media.alternateLocalRelativePath));
            } else if (!media.alternateCanonicalUrl.isEmpty()) {
                mappedValues.append(QStringLiteral("alt=%1").arg(media.alternateCanonicalUrl));
            }
            if (!media.posterLocalRelativePath.isEmpty()) {
                mappedValues.append(QStringLiteral("poster=%1").arg(media.posterLocalRelativePath));
            } else if (!media.posterCanonicalUrl.isEmpty()) {
                mappedValues.append(QStringLiteral("poster=%1").arg(media.posterCanonicalUrl));
            }
            bodyTextWithTokens += QStringLiteral("\n%1 %2").arg(media.token, mappedValues.join(QStringLiteral(" ")));
        }
    }

    const QString effectiveBodyText = bodyTextWithTokens.isEmpty() && detail.tombstone
        ? QStringLiteral("[TOMBSTONE] %1").arg(detail.tombstoneReason)
        : bodyTextWithTokens;
    const QString effectiveBodyHtml = detail.bodyHtml.isEmpty() && detail.tombstone
        ? QStringLiteral("<div class=\"tombstone_notice\">%1</div>").arg(detail.tombstoneReason.toHtmlEscaped())
        : detail.bodyHtml;

    QJsonObject root;
    root.insert(QStringLiteral("comment_sn"), detail.commentSn);
    root.insert(QStringLiteral("article_sn"), detail.articleSn);
    root.insert(QStringLiteral("board_cd"), detail.boardCd);
    root.insert(QStringLiteral("author_display"), detail.authorDisplay);
    root.insert(QStringLiteral("source_url"), detail.sourceUrl);
    root.insert(QStringLiteral("canonical_url"), detail.canonicalUrl);
    root.insert(QStringLiteral("parser_version"), detail.parserVersion);
    root.insert(QStringLiteral("created_at"), detail.createdAt.isValid() ? detail.createdAt.toString(Qt::ISODateWithMs) : QString());
    root.insert(QStringLiteral("updated_at"), detail.updatedAt.isValid() ? detail.updatedAt.toString(Qt::ISODateWithMs) : QString());
    root.insert(QStringLiteral("created_at_text"), detail.createdAtText);
    root.insert(QStringLiteral("updated_at_text"), detail.updatedAtText);
    root.insert(QStringLiteral("fetched_at"), detail.fetchedAt.toString(Qt::ISODateWithMs));
    root.insert(QStringLiteral("body_text"), effectiveBodyText);
    root.insert(QStringLiteral("body_html"), effectiveBodyHtml);
    root.insert(QStringLiteral("images"), imageArray);
    root.insert(QStringLiteral("media"), mediaArray);
    root.insert(QStringLiteral("tombstone"), detail.tombstone);
    root.insert(QStringLiteral("tombstone_reason"), detail.tombstoneReason);

    QSqlQuery latestCommentQuery(db);
    latestCommentQuery.prepare(QStringLiteral(
        "SELECT revision_no, article_sn, board_cd, source_url, canonical_url, created_at, updated_at, "
        "created_at_text, updated_at_text, parser_version, body_text, image_count, media_count, author_display "
        "FROM comment_revisions "
        "WHERE comment_sn=:comment_sn "
        "ORDER BY revision_no DESC LIMIT 1"));
    latestCommentQuery.bindValue(QStringLiteral(":comment_sn"), detail.commentSn);
    if (!latestCommentQuery.exec()) {
        db.rollback();
        return false;
    }
    if (latestCommentQuery.next()) {
        const bool sameRevision =
            latestCommentQuery.value(1).toString() == detail.articleSn &&
            latestCommentQuery.value(2).toString() == detail.boardCd &&
            latestCommentQuery.value(3).toString() == detail.sourceUrl &&
            latestCommentQuery.value(4).toString() == detail.canonicalUrl &&
            latestCommentQuery.value(5).toString() == (detail.createdAt.isValid() ? detail.createdAt.toString(Qt::ISODateWithMs) : QString()) &&
            latestCommentQuery.value(6).toString() == (detail.updatedAt.isValid() ? detail.updatedAt.toString(Qt::ISODateWithMs) : QString()) &&
            latestCommentQuery.value(7).toString() == detail.createdAtText &&
            latestCommentQuery.value(8).toString() == detail.updatedAtText &&
            latestCommentQuery.value(9).toString() == detail.parserVersion &&
            latestCommentQuery.value(10).toString() == effectiveBodyText &&
            latestCommentQuery.value(11).toInt() == detail.images.size() &&
            latestCommentQuery.value(12).toInt() == detail.media.size() &&
            latestCommentQuery.value(13).toString() == detail.authorDisplay;
        if (sameRevision) {
            const int existingRevisionNo = latestCommentQuery.value(0).toInt();
            query.prepare(QStringLiteral("UPDATE seed_items SET status_text=:status_text WHERE comment_sn=:comment_sn AND entity_type='comment'"));
            query.bindValue(QStringLiteral(":status_text"), detail.tombstone ? QStringLiteral("tombstone") : QStringLiteral("backed_up"));
            query.bindValue(QStringLiteral(":comment_sn"), detail.commentSn);
            if (!query.exec()) {
                db.rollback();
                return false;
            }

            query.prepare(QStringLiteral(
                "UPDATE job_queue SET status=:status, updated_at=:updated_at "
                "WHERE job_type='comment' AND entity_key=:entity_key"));
            query.bindValue(QStringLiteral(":status"), detail.tombstone ? QStringLiteral("tombstone") : QStringLiteral("done"));
            query.bindValue(QStringLiteral(":updated_at"), detail.fetchedAt.toString(Qt::ISODateWithMs));
            query.bindValue(QStringLiteral(":entity_key"), RecordKey::comment(detail.articleSn, detail.commentSn));
            if (!query.exec()) {
                db.rollback();
                return false;
            }

            const bool committed = db.commit();
            if (committed && revisionNo != nullptr) {
                *revisionNo = existingRevisionNo;
            }
            return committed;
        }
    }

    QSaveFile jsonFile(jsonPath);
    if (!jsonFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        db.rollback();
        return false;
    }
    jsonFile.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!jsonFile.commit()) {
        db.rollback();
        return false;
    }

    QString localizedBodyHtml = effectiveBodyHtml;
    for (const ArticleImageRecord &image : detail.images) {
        if (!image.localRelativePath.isEmpty()) {
            localizedBodyHtml.replace(image.originalUrl, image.localRelativePath);
            localizedBodyHtml.replace(image.canonicalUrl, image.localRelativePath);
        }
    }
    for (const CommentMediaRecord &media : detail.media) {
        if (!media.localRelativePath.isEmpty()) {
            localizedBodyHtml.replace(media.originalUrl, media.localRelativePath);
            localizedBodyHtml.replace(media.canonicalUrl, media.localRelativePath);
        }
        if (!media.alternateLocalRelativePath.isEmpty()) {
            localizedBodyHtml.replace(media.alternateUrl, media.alternateLocalRelativePath);
            localizedBodyHtml.replace(media.alternateCanonicalUrl, media.alternateLocalRelativePath);
        }
        if (!media.posterLocalRelativePath.isEmpty()) {
            localizedBodyHtml.replace(media.posterUrl, media.posterLocalRelativePath);
            localizedBodyHtml.replace(media.posterCanonicalUrl, media.posterLocalRelativePath);
        }
    }

    QString mediaHtml;
    if (!detail.media.isEmpty()) {
        QStringList items;
        for (const CommentMediaRecord &media : detail.media) {
            const QString primaryPath = media.localRelativePath.isEmpty() ? media.canonicalUrl : media.localRelativePath;
            const QString alternatePath = media.alternateLocalRelativePath.isEmpty()
                ? media.alternateCanonicalUrl
                : media.alternateLocalRelativePath;
            const QString posterPath = media.posterLocalRelativePath.isEmpty()
                ? media.posterCanonicalUrl
                : media.posterLocalRelativePath;

            QString preview;
            if (media.mediaKind == QStringLiteral("video") || media.mediaKind == QStringLiteral("gif")) {
                if (!primaryPath.isEmpty()) {
                    preview += QStringLiteral("<video controls preload=\"metadata\" style=\"max-width:100%%;\" src=\"%1\"")
                                   .arg(primaryPath.toHtmlEscaped());
                    if (!posterPath.isEmpty()) {
                        preview += QStringLiteral(" poster=\"%1\"").arg(posterPath.toHtmlEscaped());
                    }
                    preview += QStringLiteral("></video>");
                }
            }
            if (preview.isEmpty() && !posterPath.isEmpty()) {
                preview = QStringLiteral("<img src=\"%1\" style=\"max-width:100%%;\"/>").arg(posterPath.toHtmlEscaped());
            }

            QStringList links;
            if (!primaryPath.isEmpty()) {
                links.append(QStringLiteral("<a href=\"%1\">primary</a>").arg(primaryPath.toHtmlEscaped()));
            }
            if (!alternatePath.isEmpty()) {
                links.append(QStringLiteral("<a href=\"%1\">alternate</a>").arg(alternatePath.toHtmlEscaped()));
            }
            if (!posterPath.isEmpty()) {
                links.append(QStringLiteral("<a href=\"%1\">poster</a>").arg(posterPath.toHtmlEscaped()));
            }

            items.append(QStringLiteral(
                             "<div style=\"border:1px solid #ddd; border-radius:8px; padding:8px; margin:8px 0;\">"
                             "<div style=\"font-weight:600; margin-bottom:6px;\">%1 (%2)</div>"
                             "%3"
                             "<div style=\"margin-top:6px;\">%4</div>"
                             "</div>")
                             .arg(media.token.toHtmlEscaped(),
                                  media.mediaKind.toHtmlEscaped(),
                                  preview,
                                  links.join(QStringLiteral(" | "))));
        }

        mediaHtml = QStringLiteral(
            "<section style=\"margin-top:16px;\">"
            "<h2 style=\"font-size:16px;\">Comment Media</h2>"
            "%1"
            "</section>").arg(items.join(QString()));
    }

    const QString title = QStringLiteral("comment %1").arg(detail.commentSn);
    const QString tombstoneHtml = detail.tombstone
        ? QStringLiteral("<p style=\"padding:8px 12px; background:#fff4e5; border:1px solid #f5c26b; border-radius:8px;\">"
                         "이 항목은 tombstone 으로 저장되었습니다. %1</p>").arg(detail.tombstoneReason.toHtmlEscaped())
        : QString();
    const QString localHtml = QStringLiteral(
        "<html><head><meta charset=\"utf-8\"><title>%1</title></head>"
        "<body><h1>%1</h1><p>작성일시: %2</p><p>수정일시: %3</p>%6<div>%4</div>%5</body></html>")
                                  .arg(title.toHtmlEscaped(),
                                       detail.createdAtText.toHtmlEscaped(),
                                       detail.updatedAtText.toHtmlEscaped(),
                                       localizedBodyHtml,
                                       mediaHtml,
                                       tombstoneHtml);
    QSaveFile htmlFile(htmlPath);
    if (!htmlFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        db.rollback();
        return false;
    }
    htmlFile.write(localHtml.toUtf8());
    if (!htmlFile.commit()) {
        db.rollback();
        return false;
    }

    query.prepare(QStringLiteral(
        "INSERT INTO comment_revisions ("
        "comment_sn, revision_no, article_sn, board_cd, author_display, source_url, canonical_url, created_at, updated_at, "
        "created_at_text, updated_at_text, fetched_at, parser_version, body_text, local_json_path, local_html_path, image_count, media_count"
        ") VALUES ("
        ":comment_sn, :revision_no, :article_sn, :board_cd, :author_display, :source_url, :canonical_url, :created_at, :updated_at, "
        ":created_at_text, :updated_at_text, :fetched_at, :parser_version, :body_text, :local_json_path, :local_html_path, :image_count, :media_count"
        ")"));
    query.bindValue(QStringLiteral(":comment_sn"), detail.commentSn);
    query.bindValue(QStringLiteral(":revision_no"), nextRevision);
    query.bindValue(QStringLiteral(":article_sn"), detail.articleSn);
    query.bindValue(QStringLiteral(":board_cd"), detail.boardCd);
    query.bindValue(QStringLiteral(":author_display"), detail.authorDisplay);
    query.bindValue(QStringLiteral(":source_url"), detail.sourceUrl);
    query.bindValue(QStringLiteral(":canonical_url"), detail.canonicalUrl);
    query.bindValue(QStringLiteral(":created_at"), detail.createdAt.isValid() ? detail.createdAt.toString(Qt::ISODateWithMs) : QString());
    query.bindValue(QStringLiteral(":updated_at"), detail.updatedAt.isValid() ? detail.updatedAt.toString(Qt::ISODateWithMs) : QString());
    query.bindValue(QStringLiteral(":created_at_text"), detail.createdAtText);
    query.bindValue(QStringLiteral(":updated_at_text"), detail.updatedAtText);
    query.bindValue(QStringLiteral(":fetched_at"), detail.fetchedAt.toString(Qt::ISODateWithMs));
    query.bindValue(QStringLiteral(":parser_version"), detail.parserVersion);
    query.bindValue(QStringLiteral(":body_text"), effectiveBodyText);
    query.bindValue(QStringLiteral(":local_json_path"), jsonPath);
    query.bindValue(QStringLiteral(":local_html_path"), htmlPath);
    query.bindValue(QStringLiteral(":image_count"), detail.images.size());
    query.bindValue(QStringLiteral(":media_count"), detail.media.size());
    if (!query.exec()) {
        db.rollback();
        return false;
    }

    const QString recordKey = RecordKey::comment(detail.articleSn, detail.commentSn);
    const QString sourceUrl = detail.sourceUrl.contains(QLatin1Char('#'))
        ? detail.sourceUrl
        : QStringLiteral("%1#%2").arg(detail.sourceUrl, detail.commentSn);
    const QString seedTitle = detail.tombstone
        ? QStringLiteral("comment %1").arg(detail.commentSn)
        : effectiveBodyText.left(120).trimmed();
    query.prepare(QStringLiteral(
        "INSERT INTO seed_items ("
        "record_key, entity_type, page_type, page_no, board_cd, article_sn, comment_sn, title, author_display, "
        "source_url, canonical_url, status_text, timestamp_text, created_at, fetched_at, parser_version, tombstone, missing_href"
        ") VALUES ("
        ":record_key, 'comment', 'thread_comments', 0, :board_cd, :article_sn, :comment_sn, :title, :author_display, "
        ":source_url, :canonical_url, :status_text, :timestamp_text, :created_at, :fetched_at, :parser_version, :tombstone, 0"
        ") "
        "ON CONFLICT(record_key) DO UPDATE SET "
        "entity_type=excluded.entity_type, page_type=excluded.page_type, page_no=excluded.page_no, "
        "board_cd=excluded.board_cd, article_sn=excluded.article_sn, comment_sn=excluded.comment_sn, "
        "title=excluded.title, author_display=excluded.author_display, source_url=excluded.source_url, canonical_url=excluded.canonical_url, "
        "status_text=excluded.status_text, timestamp_text=excluded.timestamp_text, created_at=excluded.created_at, "
        "fetched_at=excluded.fetched_at, parser_version=excluded.parser_version, tombstone=excluded.tombstone, missing_href=excluded.missing_href"));
    query.bindValue(QStringLiteral(":record_key"), recordKey);
    query.bindValue(QStringLiteral(":board_cd"), detail.boardCd);
    query.bindValue(QStringLiteral(":article_sn"), detail.articleSn);
    query.bindValue(QStringLiteral(":comment_sn"), detail.commentSn);
    query.bindValue(QStringLiteral(":title"), seedTitle);
    query.bindValue(QStringLiteral(":author_display"), detail.authorDisplay);
    query.bindValue(QStringLiteral(":source_url"), sourceUrl);
    query.bindValue(QStringLiteral(":canonical_url"), detail.canonicalUrl);
    query.bindValue(QStringLiteral(":status_text"), detail.tombstone ? QStringLiteral("tombstone") : QStringLiteral("backed_up"));
    query.bindValue(QStringLiteral(":timestamp_text"), detail.createdAtText);
    query.bindValue(QStringLiteral(":created_at"), detail.createdAt.isValid() ? detail.createdAt.toString(Qt::ISODateWithMs) : QString());
    query.bindValue(QStringLiteral(":fetched_at"), detail.fetchedAt.toString(Qt::ISODateWithMs));
    query.bindValue(QStringLiteral(":parser_version"), detail.parserVersion);
    query.bindValue(QStringLiteral(":tombstone"), detail.tombstone ? 1 : 0);
    if (!query.exec()) {
        db.rollback();
        return false;
    }

    query.prepare(QStringLiteral("UPDATE seed_items SET status_text=:status_text WHERE comment_sn=:comment_sn AND entity_type='comment'"));
    query.bindValue(QStringLiteral(":status_text"), detail.tombstone ? QStringLiteral("tombstone") : QStringLiteral("backed_up"));
    query.bindValue(QStringLiteral(":comment_sn"), detail.commentSn);
    if (!query.exec()) {
        db.rollback();
        return false;
    }

    query.prepare(QStringLiteral(
        "UPDATE job_queue SET status=:status, updated_at=:updated_at "
        "WHERE job_type='comment' AND entity_key=:entity_key"));
    query.bindValue(QStringLiteral(":status"), detail.tombstone ? QStringLiteral("tombstone") : QStringLiteral("done"));
    query.bindValue(QStringLiteral(":updated_at"), detail.fetchedAt.toString(Qt::ISODateWithMs));
    query.bindValue(QStringLiteral(":entity_key"), RecordKey::comment(detail.articleSn, detail.commentSn));
    if (!query.exec()) {
        db.rollback();
        return false;
    }

    const bool committed = db.commit();
    if (committed && revisionNo != nullptr) {
        *revisionNo = nextRevision;
    }
    return committed;
}
