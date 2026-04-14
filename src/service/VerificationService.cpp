#include "service/VerificationService.h"

#include "core/FailureReasonPolicy.h"
#include "core/RecordKey.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSet>

namespace {
QString resolvedAssetPath(const QString &baseDir,
                          const QString &absolutePath,
                          const QString &relativePath)
{
    if (!absolutePath.trimmed().isEmpty()) {
        return absolutePath;
    }
    if (!relativePath.trimmed().isEmpty()) {
        return QDir(baseDir).absoluteFilePath(relativePath);
    }
    return QString();
}

bool existingFile(const QString &path)
{
    return !path.trimmed().isEmpty() && QFileInfo::exists(path) && QFileInfo(path).isFile();
}

void appendVerificationIssue(BackupVerificationReport *report,
                             const QString &severity,
                             const QString &scope,
                             const QString &entityKey,
                             const QString &message)
{
    if (report == nullptr) {
        return;
    }

    BackupVerificationIssue issue;
    issue.severity = severity;
    issue.scope = scope;
    issue.entityKey = entityKey;
    issue.message = message;
    report->issues.append(issue);
    if (severity == QStringLiteral("warning")) {
        report->warningCount += 1;
    } else if (severity == QStringLiteral("error")) {
        report->errorCount += 1;
    }
}

QString mergedRepairPayload(const QString &existingPayload,
                            const QString &repairReason,
                            const QDateTime &verifiedAt)
{
    QJsonObject root;
    if (!existingPayload.trimmed().isEmpty()) {
        const QJsonDocument existingDoc = QJsonDocument::fromJson(existingPayload.toUtf8());
        if (existingDoc.isObject()) {
            root = existingDoc.object();
        }
    }

    root.insert(QStringLiteral("verification_state"), QStringLiteral("repair_queued"));
    root.insert(QStringLiteral("verification_repair_reason"), repairReason);
    root.insert(QStringLiteral("verification_queued_at"), verifiedAt.toString(Qt::ISODateWithMs));
    return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

QString loadCrawlState(const QString &connectionName, const QString &key)
{
    QSqlDatabase db = QSqlDatabase::database(connectionName);
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT state_value FROM crawl_state WHERE state_key=:key"));
    query.bindValue(QStringLiteral(":key"), key);
    if (!query.exec() || !query.next()) {
        return QString();
    }
    return query.value(0).toString();
}

bool hasIncompleteSeedAnalysis(const QString &connectionName)
{
    const int nextPageNo = loadCrawlState(connectionName, QStringLiteral("seed/articles/next_page_no")).toInt();
    const int lastPageNo = loadCrawlState(connectionName, QStringLiteral("seed/articles/last_page_no")).toInt();
    return nextPageNo > 0 && lastPageNo >= nextPageNo;
}

int pendingJobCount(const QString &connectionName, const QString &boardCd, const QString &jobType)
{
    QSqlDatabase db = QSqlDatabase::database(connectionName);
    QSqlQuery query(db);
    QString sql = QStringLiteral(
        "SELECT COUNT(*) "
        "FROM job_queue jq "
        "JOIN seed_items s ON s.record_key=jq.entity_key "
        "WHERE s.board_cd=:board_cd "
        "AND jq.job_type=:job_type "
        "AND jq.status IN ('queued','running','retry_wait')");
    if (jobType == QStringLiteral("comment")) {
        sql += QStringLiteral(" AND jq.entity_key LIKE 'article:%'");
    }
    query.prepare(sql);
    query.bindValue(QStringLiteral(":board_cd"), boardCd);
    query.bindValue(QStringLiteral(":job_type"), jobType);
    if (!query.exec() || !query.next()) {
        return 0;
    }
    return query.value(0).toInt();
}
}

VerificationService::VerificationService(const QString &connectionName,
                                         const QString &boardCd,
                                         const QString &dbPath,
                                         const QString &manifestPath,
                                         const QString &reportPath,
                                         const QString &sourceSnapshotHash,
                                         bool readOnly)
    : m_connectionName(connectionName)
    , m_boardCd(boardCd)
    , m_dbPath(dbPath)
    , m_manifestPath(manifestPath)
    , m_reportPath(reportPath)
    , m_sourceSnapshotHash(sourceSnapshotHash)
    , m_readOnly(readOnly)
{
}

BackupVerificationReport VerificationService::verifyLocalBackup(bool applyRepairQueue) const
{
    BackupVerificationReport report;
    report.verifiedAt = QDateTime::currentDateTime();
    report.boardCd = m_boardCd;
    report.reportSchemaVersion = QStringLiteral("2026.04.14-a");
    report.sourceSnapshotHash = m_sourceSnapshotHash;

    if (!existingFile(m_dbPath)) {
        report.inconsistencyCount += 1;
        report.blockingErrors.append(QStringLiteral("missing_backup_db"));
        appendVerificationIssue(&report,
                                QStringLiteral("error"),
                                QStringLiteral("storage"),
                                QStringLiteral("backup.db"),
                                QStringLiteral("backup.db 파일이 없습니다."));
        return report;
    }

    if (!QFileInfo::exists(m_manifestPath)) {
        report.inconsistencyCount += 1;
        appendVerificationIssue(&report,
                                QStringLiteral("error"),
                                QStringLiteral("storage"),
                                QStringLiteral("manifest.json"),
                                QStringLiteral("manifest.json 파일이 없습니다."));
    }

    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    if (!db.isOpen()) {
        report.inconsistencyCount += 1;
        report.blockingErrors.append(QStringLiteral("database_open_failed"));
        appendVerificationIssue(&report,
                                QStringLiteral("error"),
                                QStringLiteral("storage"),
                                QStringLiteral("database"),
                                QStringLiteral("백업 DB를 열 수 없습니다."));
        return report;
    }

    QMap<QString, QString> seedPayloadByRecordKey;
    QMap<QString, QStringList> articleRepairReasons;
    QMap<QString, QStringList> commentRepairReasons;

    const auto addArticleRepair = [&articleRepairReasons](const QString &recordKey, const QString &reason) {
        if (!recordKey.isEmpty() && !reason.isEmpty()) {
            articleRepairReasons[recordKey].append(reason);
        }
    };
    const auto addCommentRepair = [&commentRepairReasons](const QString &recordKey, const QString &reason) {
        if (!recordKey.isEmpty() && !reason.isEmpty()) {
            commentRepairReasons[recordKey].append(reason);
        }
    };

    QSqlQuery seedQuery(db);
    seedQuery.prepare(QStringLiteral(
        "SELECT s.record_key, s.article_sn, s.board_cd, s.source_url, s.canonical_url, s.author_display, s.timestamp_text, "
        "COALESCE(aj.status, ''), COALESCE(cj.status, ''), COALESCE(cj.payload_json, ''), "
        "COALESCE((SELECT MAX(ar.revision_no) FROM article_revisions ar WHERE ar.article_sn=s.article_sn), 0), "
        "COALESCE((SELECT ar.comment_count_expected FROM article_revisions ar WHERE ar.article_sn=s.article_sn ORDER BY ar.revision_no DESC LIMIT 1), -1) "
        "FROM seed_items s "
        "LEFT JOIN job_queue aj ON aj.job_type='article' AND aj.entity_key=s.record_key "
        "LEFT JOIN job_queue cj ON cj.job_type='comment' AND cj.entity_key=s.record_key "
        "WHERE s.entity_type='article' AND s.board_cd=:board_cd "
        "ORDER BY datetime(s.created_at) ASC, s.rowid ASC"));
    seedQuery.bindValue(QStringLiteral(":board_cd"), m_boardCd);
    if (seedQuery.exec()) {
        while (seedQuery.next()) {
            const QString recordKey = seedQuery.value(0).toString();
            const QString articleSn = seedQuery.value(1).toString();
            const QString boardCd = seedQuery.value(2).toString();
            const QString sourceUrl = seedQuery.value(3).toString();
            const QString canonicalUrl = seedQuery.value(4).toString();
            const QString authorDisplay = seedQuery.value(5).toString();
            const QString timestampText = seedQuery.value(6).toString();
            const QString articleJobStatus = seedQuery.value(7).toString();
            const QString commentJobStatus = seedQuery.value(8).toString();
            const QString commentJobPayload = seedQuery.value(9).toString();
            const int latestArticleRevision = seedQuery.value(10).toInt();
            const int commentCountExpected = seedQuery.value(11).toInt();
            report.articleSeedCount += 1;

            QJsonObject payload;
            payload.insert(QStringLiteral("board_cd"), boardCd);
            payload.insert(QStringLiteral("article_sn"), articleSn);
            payload.insert(QStringLiteral("author_display"), authorDisplay);
            payload.insert(QStringLiteral("source_url"), sourceUrl);
            payload.insert(QStringLiteral("canonical_url"), canonicalUrl);
            payload.insert(QStringLiteral("timestamp_text"), timestampText);
            seedPayloadByRecordKey.insert(recordKey, QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact)));

            const auto inspectJobStatus = [&report, &recordKey](const QString &scope, const QString &status) {
                if (status.isEmpty()) {
                    report.missingJobCount += 1;
                    report.inconsistencyCount += 1;
                    appendVerificationIssue(&report, QStringLiteral("error"), scope, recordKey,
                                            QStringLiteral("%1 job 이 없습니다.").arg(scope));
                    return;
                }
                if (status == QStringLiteral("queued")
                    || status == QStringLiteral("running")
                    || status == QStringLiteral("retry_wait")
                    || status == QStringLiteral("partial")) {
                    report.pendingJobCount += 1;
                    appendVerificationIssue(&report, QStringLiteral("warning"), scope, recordKey,
                                            QStringLiteral("%1 job 상태가 아직 완료되지 않았습니다: %2").arg(scope, status));
                    return;
                }
                if (status == QStringLiteral("failed")) {
                    report.failedJobCount += 1;
                    report.inconsistencyCount += 1;
                    appendVerificationIssue(&report, QStringLiteral("error"), scope, recordKey,
                                            QStringLiteral("%1 job 이 failed 상태입니다.").arg(scope));
                }
            };

            inspectJobStatus(QStringLiteral("article_job"), articleJobStatus);
            inspectJobStatus(QStringLiteral("comment_thread_job"), commentJobStatus);

            if (articleJobStatus.isEmpty()) {
                addArticleRepair(recordKey, QStringLiteral("missing_article_job"));
            } else if (articleJobStatus == QStringLiteral("failed")) {
                addArticleRepair(recordKey, QStringLiteral("failed_article_job"));
            }

            if (commentJobStatus.isEmpty()) {
                addCommentRepair(recordKey, QStringLiteral("missing_comment_thread_job"));
            } else if (commentJobStatus == QStringLiteral("failed")) {
                const QString reasonCode = FailureReasonPolicy::extractReasonCodeFromPayload(commentJobPayload);
                const bool knownZeroComment = (commentCountExpected == 0)
                    && (reasonCode.startsWith(QStringLiteral("empty_comment_fragment")) || reasonCode.isEmpty());
                if (knownZeroComment) {
                    appendVerificationIssue(&report, QStringLiteral("warning"), QStringLiteral("comment_thread_job"), recordKey,
                                            QStringLiteral("comment thread failed 이지만 expected comment count=0 으로 확인되어 자동 repair 대상에서 제외됩니다."));
                } else if (FailureReasonPolicy::isCommentRepairableReason(reasonCode, false)) {
                    addCommentRepair(recordKey, QStringLiteral("failed_comment_thread_job:%1").arg(reasonCode));
                } else {
                    appendVerificationIssue(&report, QStringLiteral("warning"), QStringLiteral("comment_thread_job"), recordKey,
                                            QStringLiteral("comment thread failed 이지만 reason 기반 자동 repair 대상이 아닙니다: %1").arg(reasonCode.isEmpty() ? QStringLiteral("unknown") : reasonCode));
                }
            }

            if ((articleJobStatus == QStringLiteral("done") || articleJobStatus == QStringLiteral("tombstone"))
                && latestArticleRevision <= 0) {
                report.inconsistencyCount += 1;
                addArticleRepair(recordKey, QStringLiteral("missing_article_revision"));
                appendVerificationIssue(&report, QStringLiteral("error"), QStringLiteral("article_revision"), recordKey,
                                        QStringLiteral("article job 은 %1 이지만 저장된 article revision 이 없습니다. article=%2")
                                            .arg(articleJobStatus, articleSn));
            }
        }
    } else {
        report.inconsistencyCount += 1;
        appendVerificationIssue(&report, QStringLiteral("error"), QStringLiteral("storage"), QStringLiteral("seed_items"),
                                QStringLiteral("seed_items / job_queue 조회에 실패했습니다."));
    }

    QSqlQuery articleQuery(db);
    articleQuery.prepare(QStringLiteral(
        "SELECT article_sn, revision_no, local_json_path, local_html_path, image_count "
        "FROM article_revisions "
        "WHERE board_cd=:board_cd "
        "ORDER BY article_sn ASC, revision_no ASC"));
    articleQuery.bindValue(QStringLiteral(":board_cd"), m_boardCd);
    if (articleQuery.exec()) {
        while (articleQuery.next()) {
            const QString articleSn = articleQuery.value(0).toString();
            const int revisionNo = articleQuery.value(1).toInt();
            const QString jsonPath = articleQuery.value(2).toString();
            const QString htmlPath = articleQuery.value(3).toString();
            const int imageCount = articleQuery.value(4).toInt();
            const QString entityKey = RecordKey::articleRevision(articleSn, revisionNo);
            const QString articleRecordKey = RecordKey::article(articleSn);
            report.articleRevisionCount += 1;

            if (!existingFile(jsonPath)) {
                report.missingFileCount += 1;
                report.inconsistencyCount += 1;
                addArticleRepair(articleRecordKey, QStringLiteral("missing_article_json"));
                appendVerificationIssue(&report, QStringLiteral("error"), QStringLiteral("article_json"), entityKey,
                                        QStringLiteral("article.json 파일이 없습니다: %1").arg(jsonPath));
            } else {
                report.checkedFileCount += 1;
                QFile jsonFile(jsonPath);
                if (!jsonFile.open(QIODevice::ReadOnly)) {
                    report.inconsistencyCount += 1;
                    addArticleRepair(articleRecordKey, QStringLiteral("unreadable_article_json"));
                    appendVerificationIssue(&report, QStringLiteral("error"), QStringLiteral("article_json"), entityKey,
                                            QStringLiteral("article.json 파일을 열 수 없습니다."));
                } else {
                    const QJsonDocument jsonDoc = QJsonDocument::fromJson(jsonFile.readAll());
                    if (!jsonDoc.isObject()) {
                        report.inconsistencyCount += 1;
                        addArticleRepair(articleRecordKey, QStringLiteral("invalid_article_json"));
                        appendVerificationIssue(&report, QStringLiteral("error"), QStringLiteral("article_json"), entityKey,
                                                QStringLiteral("article.json 형식이 잘못되었습니다."));
                    } else {
                        const QJsonObject root = jsonDoc.object();
                        if (root.value(QStringLiteral("article_sn")).toString() != articleSn) {
                            report.inconsistencyCount += 1;
                            addArticleRepair(articleRecordKey, QStringLiteral("article_sn_mismatch"));
                            appendVerificationIssue(&report, QStringLiteral("error"), QStringLiteral("article_json"), entityKey,
                                                    QStringLiteral("article.json 의 article_sn 이 DB 와 다릅니다."));
                        }
                        const QJsonArray images = root.value(QStringLiteral("images")).toArray();
                        if (images.size() != imageCount) {
                            report.inconsistencyCount += 1;
                            addArticleRepair(articleRecordKey, QStringLiteral("article_image_count_mismatch"));
                            appendVerificationIssue(&report, QStringLiteral("error"), QStringLiteral("article_json"), entityKey,
                                                    QStringLiteral("article image_count 가 DB 와 다릅니다. db=%1 json=%2")
                                                        .arg(imageCount)
                                                        .arg(images.size()));
                        }
                        const QString baseDir = QFileInfo(jsonPath).absolutePath();
                        for (const QJsonValue &value : images) {
                            const QJsonObject image = value.toObject();
                            const QString assetPath = resolvedAssetPath(baseDir,
                                                                        image.value(QStringLiteral("local_file_path")).toString(),
                                                                        image.value(QStringLiteral("local_relative_path")).toString());
                            if (!assetPath.isEmpty()) {
                                report.checkedFileCount += 1;
                                if (!existingFile(assetPath)) {
                                    report.missingFileCount += 1;
                                    report.inconsistencyCount += 1;
                                    addArticleRepair(articleRecordKey, QStringLiteral("missing_article_asset"));
                                    appendVerificationIssue(&report, QStringLiteral("error"), QStringLiteral("article_asset"), entityKey,
                                                            QStringLiteral("article image asset 파일이 없습니다: %1").arg(assetPath));
                                }
                            }
                        }
                    }
                }
            }

            if (!existingFile(htmlPath)) {
                report.missingFileCount += 1;
                report.inconsistencyCount += 1;
                addArticleRepair(articleRecordKey, QStringLiteral("missing_article_html"));
                appendVerificationIssue(&report, QStringLiteral("error"), QStringLiteral("article_html"), entityKey,
                                        QStringLiteral("article_local.html 파일이 없습니다: %1").arg(htmlPath));
            } else {
                report.checkedFileCount += 1;
            }
        }
    } else {
        report.inconsistencyCount += 1;
        appendVerificationIssue(&report, QStringLiteral("error"), QStringLiteral("storage"), QStringLiteral("article_revisions"),
                                QStringLiteral("article_revisions 조회에 실패했습니다."));
    }

    QSqlQuery commentQuery(db);
    commentQuery.prepare(QStringLiteral(
        "SELECT comment_sn, article_sn, revision_no, local_json_path, local_html_path, image_count, media_count "
        "FROM comment_revisions "
        "WHERE board_cd=:board_cd "
        "ORDER BY comment_sn ASC, revision_no ASC"));
    commentQuery.bindValue(QStringLiteral(":board_cd"), m_boardCd);
    if (commentQuery.exec()) {
        while (commentQuery.next()) {
            const QString commentSn = commentQuery.value(0).toString();
            const QString articleSn = commentQuery.value(1).toString();
            const int revisionNo = commentQuery.value(2).toInt();
            const QString jsonPath = commentQuery.value(3).toString();
            const QString htmlPath = commentQuery.value(4).toString();
            const int imageCount = commentQuery.value(5).toInt();
            const int mediaCount = commentQuery.value(6).toInt();
            const QString entityKey = RecordKey::commentRevision(articleSn, commentSn, revisionNo);
            const QString articleRecordKey = RecordKey::article(articleSn);
            report.commentRevisionCount += 1;

            if (!existingFile(jsonPath)) {
                report.missingFileCount += 1;
                report.inconsistencyCount += 1;
                addCommentRepair(articleRecordKey, QStringLiteral("missing_comment_json"));
                appendVerificationIssue(&report, QStringLiteral("error"), QStringLiteral("comment_json"), entityKey,
                                        QStringLiteral("comment.json 파일이 없습니다: %1").arg(jsonPath));
            } else {
                report.checkedFileCount += 1;
                QFile jsonFile(jsonPath);
                if (!jsonFile.open(QIODevice::ReadOnly)) {
                    report.inconsistencyCount += 1;
                    addCommentRepair(articleRecordKey, QStringLiteral("unreadable_comment_json"));
                    appendVerificationIssue(&report, QStringLiteral("error"), QStringLiteral("comment_json"), entityKey,
                                            QStringLiteral("comment.json 파일을 열 수 없습니다."));
                } else {
                    const QJsonDocument jsonDoc = QJsonDocument::fromJson(jsonFile.readAll());
                    if (!jsonDoc.isObject()) {
                        report.inconsistencyCount += 1;
                        addCommentRepair(articleRecordKey, QStringLiteral("invalid_comment_json"));
                        appendVerificationIssue(&report, QStringLiteral("error"), QStringLiteral("comment_json"), entityKey,
                                                QStringLiteral("comment.json 형식이 잘못되었습니다."));
                    } else {
                        const QJsonObject root = jsonDoc.object();
                        if (root.value(QStringLiteral("comment_sn")).toString() != commentSn) {
                            report.inconsistencyCount += 1;
                            addCommentRepair(articleRecordKey, QStringLiteral("comment_sn_mismatch"));
                            appendVerificationIssue(&report, QStringLiteral("error"), QStringLiteral("comment_json"), entityKey,
                                                    QStringLiteral("comment.json 의 comment_sn 이 DB 와 다릅니다."));
                        }
                        const QJsonArray images = root.value(QStringLiteral("images")).toArray();
                        const QJsonArray media = root.value(QStringLiteral("media")).toArray();
                        if (images.size() != imageCount) {
                            report.inconsistencyCount += 1;
                            addCommentRepair(articleRecordKey, QStringLiteral("comment_image_count_mismatch"));
                            appendVerificationIssue(&report, QStringLiteral("error"), QStringLiteral("comment_json"), entityKey,
                                                    QStringLiteral("comment image_count 가 DB 와 다릅니다. db=%1 json=%2")
                                                        .arg(imageCount)
                                                        .arg(images.size()));
                        }
                        if (media.size() != mediaCount) {
                            report.inconsistencyCount += 1;
                            addCommentRepair(articleRecordKey, QStringLiteral("comment_media_count_mismatch"));
                            appendVerificationIssue(&report, QStringLiteral("error"), QStringLiteral("comment_json"), entityKey,
                                                    QStringLiteral("comment media_count 가 DB 와 다릅니다. db=%1 json=%2")
                                                        .arg(mediaCount)
                                                        .arg(media.size()));
                        }

                        const QString baseDir = QFileInfo(jsonPath).absolutePath();
                        for (const QJsonValue &value : images) {
                            const QJsonObject image = value.toObject();
                            const QString assetPath = resolvedAssetPath(baseDir,
                                                                        image.value(QStringLiteral("local_file_path")).toString(),
                                                                        image.value(QStringLiteral("local_relative_path")).toString());
                            if (!assetPath.isEmpty()) {
                                report.checkedFileCount += 1;
                                if (!existingFile(assetPath)) {
                                    report.missingFileCount += 1;
                                    report.inconsistencyCount += 1;
                                    addCommentRepair(articleRecordKey, QStringLiteral("missing_comment_image_asset"));
                                    appendVerificationIssue(&report, QStringLiteral("error"), QStringLiteral("comment_asset"), entityKey,
                                                            QStringLiteral("comment image asset 파일이 없습니다: %1").arg(assetPath));
                                }
                            }
                        }

                        for (const QJsonValue &value : media) {
                            const QJsonObject item = value.toObject();
                            const QStringList assetPaths = {
                                resolvedAssetPath(baseDir,
                                                  item.value(QStringLiteral("local_file_path")).toString(),
                                                  item.value(QStringLiteral("local_relative_path")).toString()),
                                resolvedAssetPath(baseDir,
                                                  item.value(QStringLiteral("alternate_local_file_path")).toString(),
                                                  item.value(QStringLiteral("alternate_local_relative_path")).toString()),
                                resolvedAssetPath(baseDir,
                                                  item.value(QStringLiteral("poster_local_file_path")).toString(),
                                                  item.value(QStringLiteral("poster_local_relative_path")).toString())
                            };
                            for (const QString &assetPath : assetPaths) {
                                if (assetPath.isEmpty()) {
                                    continue;
                                }
                                report.checkedFileCount += 1;
                                if (!existingFile(assetPath)) {
                                    report.missingFileCount += 1;
                                    report.inconsistencyCount += 1;
                                    addCommentRepair(articleRecordKey, QStringLiteral("missing_comment_media_asset"));
                                    appendVerificationIssue(&report, QStringLiteral("error"), QStringLiteral("comment_media"), entityKey,
                                                            QStringLiteral("comment media asset 파일이 없습니다: %1").arg(assetPath));
                                }
                            }
                        }
                    }
                }
            }

            if (!existingFile(htmlPath)) {
                report.missingFileCount += 1;
                report.inconsistencyCount += 1;
                addCommentRepair(articleRecordKey, QStringLiteral("missing_comment_html"));
                appendVerificationIssue(&report, QStringLiteral("error"), QStringLiteral("comment_html"), entityKey,
                                        QStringLiteral("comment_local.html 파일이 없습니다: %1").arg(htmlPath));
            } else {
                report.checkedFileCount += 1;
            }
        }
    } else {
        report.inconsistencyCount += 1;
        appendVerificationIssue(&report, QStringLiteral("error"), QStringLiteral("storage"), QStringLiteral("comment_revisions"),
                                QStringLiteral("comment_revisions 조회에 실패했습니다."));
    }

    report.repairArticleKeys = articleRepairReasons.keys();
    report.repairCommentThreadKeys = commentRepairReasons.keys();

    if (!report.blockingErrors.isEmpty()) {
        report.recommendedResumeTarget = QStringLiteral("none");
    } else if (hasIncompleteSeedAnalysis(m_connectionName)) {
        report.recommendedResumeTarget = QStringLiteral("seed");
    } else if (!report.repairArticleKeys.isEmpty()) {
        report.recommendedResumeTarget = QStringLiteral("article");
    } else if (!report.repairCommentThreadKeys.isEmpty()) {
        report.recommendedResumeTarget = QStringLiteral("comment");
    } else if (pendingJobCount(m_connectionName, m_boardCd, QStringLiteral("article")) > 0) {
        report.recommendedResumeTarget = QStringLiteral("article");
    } else if (pendingJobCount(m_connectionName, m_boardCd, QStringLiteral("comment")) > 0) {
        report.recommendedResumeTarget = QStringLiteral("comment");
    } else {
        report.recommendedResumeTarget = QStringLiteral("none");
    }

    if (applyRepairQueue && !m_readOnly && report.blockingErrors.isEmpty()) {
        if (db.transaction()) {
            QSqlQuery updateQuery(db);
            const QString nowIso = report.verifiedAt.toString(Qt::ISODateWithMs);

            const auto applyRepair = [&](const QString &jobType,
                                         const QString &recordKey,
                                         const QStringList &reasons) {
                const QString repairReason = reasons.join(QStringLiteral(";"));
                QString payloadJson = seedPayloadByRecordKey.value(recordKey);

                QSqlQuery selectQuery(db);
                selectQuery.prepare(QStringLiteral(
                    "SELECT payload_json FROM job_queue WHERE job_type=:job_type AND entity_key=:entity_key"));
                selectQuery.bindValue(QStringLiteral(":job_type"), jobType);
                selectQuery.bindValue(QStringLiteral(":entity_key"), recordKey);
                if (selectQuery.exec() && selectQuery.next()) {
                    const QString existingPayload = selectQuery.value(0).toString();
                    if (!existingPayload.trimmed().isEmpty()) {
                        payloadJson = existingPayload;
                    }
                }

                const QString mergedPayload = mergedRepairPayload(payloadJson, repairReason, report.verifiedAt);
                updateQuery.prepare(QStringLiteral(
                    "INSERT INTO job_queue (job_type, status, entity_key, payload_json, created_at, updated_at) "
                    "VALUES (:job_type, 'queued', :entity_key, :payload_json, :created_at, :updated_at) "
                    "ON CONFLICT(job_type, entity_key) DO UPDATE SET "
                    "status='queued', payload_json=excluded.payload_json, updated_at=excluded.updated_at"));
                updateQuery.bindValue(QStringLiteral(":job_type"), jobType);
                updateQuery.bindValue(QStringLiteral(":entity_key"), recordKey);
                updateQuery.bindValue(QStringLiteral(":payload_json"), mergedPayload);
                updateQuery.bindValue(QStringLiteral(":created_at"), nowIso);
                updateQuery.bindValue(QStringLiteral(":updated_at"), nowIso);
                if (!updateQuery.exec()) {
                    return false;
                }

                updateQuery.prepare(QStringLiteral(
                    "UPDATE seed_items SET status_text='partial', fetched_at=:updated_at "
                    "WHERE record_key=:record_key"));
                updateQuery.bindValue(QStringLiteral(":updated_at"), nowIso);
                updateQuery.bindValue(QStringLiteral(":record_key"), recordKey);
                if (!updateQuery.exec()) {
                    return false;
                }

                BackupRepairAction action;
                action.jobType = jobType;
                action.entityKey = recordKey;
                action.targetStatus = QStringLiteral("queued");
                action.repairReason = repairReason;
                report.appliedRepairActions.append(action);
                return true;
            };

            bool ok = true;
            for (auto it = articleRepairReasons.cbegin(); ok && it != articleRepairReasons.cend(); ++it) {
                ok = applyRepair(QStringLiteral("article"), it.key(), it.value());
            }
            for (auto it = commentRepairReasons.cbegin(); ok && it != commentRepairReasons.cend(); ++it) {
                ok = applyRepair(QStringLiteral("comment"), it.key(), it.value());
            }

            if (ok) {
                report.appliedToQueue = db.commit();
            } else {
                db.rollback();
            }

            if (report.appliedToQueue) {
                report.appliedToQueueAt = report.verifiedAt;
            }
        }
    }

    if (!m_readOnly) {
        QDir().mkpath(QFileInfo(m_reportPath).absolutePath());
        QJsonObject root;
        root.insert(QStringLiteral("verified_at"), report.verifiedAt.toString(Qt::ISODateWithMs));
        root.insert(QStringLiteral("board_cd"), report.boardCd);
        root.insert(QStringLiteral("report_schema_version"), report.reportSchemaVersion);
        root.insert(QStringLiteral("source_snapshot_hash"), report.sourceSnapshotHash);
        root.insert(QStringLiteral("recommended_resume_target"), report.recommendedResumeTarget);
        root.insert(QStringLiteral("stale"), report.stale);
        root.insert(QStringLiteral("applied_to_queue"), report.appliedToQueue);
        root.insert(QStringLiteral("applied_to_queue_at"), report.appliedToQueueAt.toString(Qt::ISODateWithMs));
        root.insert(QStringLiteral("article_seed_count"), report.articleSeedCount);
        root.insert(QStringLiteral("article_revision_count"), report.articleRevisionCount);
        root.insert(QStringLiteral("comment_revision_count"), report.commentRevisionCount);
        root.insert(QStringLiteral("checked_file_count"), report.checkedFileCount);
        root.insert(QStringLiteral("missing_file_count"), report.missingFileCount);
        root.insert(QStringLiteral("missing_job_count"), report.missingJobCount);
        root.insert(QStringLiteral("pending_job_count"), report.pendingJobCount);
        root.insert(QStringLiteral("failed_job_count"), report.failedJobCount);
        root.insert(QStringLiteral("inconsistency_count"), report.inconsistencyCount);
        root.insert(QStringLiteral("warning_count"), report.warningCount);
        root.insert(QStringLiteral("error_count"), report.errorCount);
        root.insert(QStringLiteral("repair_article_count"), report.repairArticleKeys.size());
        root.insert(QStringLiteral("repair_comment_thread_count"), report.repairCommentThreadKeys.size());

        QJsonArray articleRepairArray;
        for (const QString &key : report.repairArticleKeys) {
            articleRepairArray.append(key);
        }
        root.insert(QStringLiteral("repair_article_keys"), articleRepairArray);

        QJsonArray commentRepairArray;
        for (const QString &key : report.repairCommentThreadKeys) {
            commentRepairArray.append(key);
        }
        root.insert(QStringLiteral("repair_comment_thread_keys"), commentRepairArray);

        QJsonArray blockingArray;
        for (const QString &error : report.blockingErrors) {
            blockingArray.append(error);
        }
        root.insert(QStringLiteral("blocking_errors"), blockingArray);

        QJsonArray actionArray;
        for (const BackupRepairAction &action : report.appliedRepairActions) {
            QJsonObject item;
            item.insert(QStringLiteral("job_type"), action.jobType);
            item.insert(QStringLiteral("entity_key"), action.entityKey);
            item.insert(QStringLiteral("target_status"), action.targetStatus);
            item.insert(QStringLiteral("repair_reason"), action.repairReason);
            actionArray.append(item);
        }
        root.insert(QStringLiteral("applied_repair_actions"), actionArray);

        QJsonArray issueArray;
        for (const BackupVerificationIssue &issue : report.issues) {
            QJsonObject item;
            item.insert(QStringLiteral("severity"), issue.severity);
            item.insert(QStringLiteral("scope"), issue.scope);
            item.insert(QStringLiteral("entity_key"), issue.entityKey);
            item.insert(QStringLiteral("message"), issue.message);
            issueArray.append(item);
        }
        root.insert(QStringLiteral("issues"), issueArray);

        QSaveFile file(m_reportPath);
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
            if (file.commit()) {
                report.reportPath = m_reportPath;
            }
        }
    }

    return report;
}
