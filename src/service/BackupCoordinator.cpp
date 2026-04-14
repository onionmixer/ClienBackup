#include "service/BackupCoordinator.h"

#include <QtGlobal>

#include <QMap>

bool BackupCoordinator::isSessionRecoverySummary(const QString &summary)
{
    return summary.startsWith(QStringLiteral("session recovery required:"));
}

BackupCoordinator::ResumeTarget BackupCoordinator::preferredResumeTarget(const QString &phaseName,
                                                                         const QString &verificationRecommendedTarget,
                                                                         bool hasIncompleteSeedAnalysis,
                                                                         int pendingArticles,
                                                                         int pendingComments)
{
    if (verificationRecommendedTarget == QStringLiteral("seed")) {
        return ResumeTarget::Seed;
    }
    if (verificationRecommendedTarget == QStringLiteral("article")) {
        return ResumeTarget::Article;
    }
    if (verificationRecommendedTarget == QStringLiteral("comment")) {
        return ResumeTarget::Comment;
    }

    if (hasIncompleteSeedAnalysis
        && (phaseName.startsWith(QStringLiteral("seed"))
            || phaseName.startsWith(QStringLiteral("resume_seed")))) {
        return ResumeTarget::Seed;
    }

    if (pendingComments > 0
        && (phaseName.startsWith(QStringLiteral("comment"))
            || phaseName.startsWith(QStringLiteral("resume_comment")))) {
        return ResumeTarget::Comment;
    }

    if (pendingArticles > 0
        && (phaseName.startsWith(QStringLiteral("article"))
            || phaseName.startsWith(QStringLiteral("full_backup"))
            || phaseName.startsWith(QStringLiteral("incremental_backup"))
            || phaseName.startsWith(QStringLiteral("resume_article")))) {
        return ResumeTarget::Article;
    }

    if (pendingArticles > 0) {
        return ResumeTarget::Article;
    }
    if (pendingComments > 0) {
        return ResumeTarget::Comment;
    }
    if (hasIncompleteSeedAnalysis) {
        return ResumeTarget::Seed;
    }
    return ResumeTarget::None;
}

int BackupCoordinator::percentFromRatio(int processed, int total)
{
    if (total <= 0) {
        return 0;
    }
    return qBound(0, (processed * 100) / total, 100);
}

BackupCoordinator::PhaseProgressResult BackupCoordinator::progressFromState(const QString &phaseName,
                                                                            bool seedBusy,
                                                                            bool articleBusy,
                                                                            bool commentBusy,
                                                                            bool hasIncompleteSeedAnalysis,
                                                                            int nextSeedPageNo,
                                                                            int lastSeedPageNo,
                                                                            const QList<JobStatusCountRecord> &jobStatusCounts,
                                                                            int currentOverallPercent,
                                                                            int currentPhasePercent)
{
    PhaseProgressResult result;
    result.overallPercent = currentOverallPercent;
    result.phasePercent = currentPhasePercent;

    if (phaseName == QStringLiteral("idle")) {
        return result;
    }

    if (phaseName.startsWith(QStringLiteral("seed"))
        || phaseName.startsWith(QStringLiteral("resume_seed"))
        || phaseName == QStringLiteral("probe")
        || phaseName == QStringLiteral("dry_run")) {
        if (hasIncompleteSeedAnalysis && lastSeedPageNo >= 0) {
            const int totalPages = qMax(1, lastSeedPageNo + 1);
            const int processedPages = qBound(0, nextSeedPageNo, totalPages);
            result.phasePercent = percentFromRatio(processedPages, totalPages);
            result.overallPercent = result.phasePercent;
        } else if (!seedBusy
                   && (phaseName.startsWith(QStringLiteral("seed"))
                       || phaseName.startsWith(QStringLiteral("resume_seed")))) {
            result.phasePercent = 100;
            result.overallPercent = 100;
        } else {
            result.phasePercent = 0;
            result.overallPercent = 0;
        }
        return result;
    }

    QMap<QString, int> articleCounts;
    QMap<QString, int> commentCounts;
    for (const JobStatusCountRecord &record : jobStatusCounts) {
        if (record.jobType == QStringLiteral("article")) {
            articleCounts[record.status] += record.count;
        } else if (record.jobType == QStringLiteral("comment")) {
            commentCounts[record.status] += record.count;
        }
    }

    const auto terminalCount = [](const QMap<QString, int> &counts) {
        return counts.value(QStringLiteral("done"))
            + counts.value(QStringLiteral("failed"))
            + counts.value(QStringLiteral("skipped"))
            + counts.value(QStringLiteral("tombstone"));
    };
    const auto totalCount = [](const QMap<QString, int> &counts) {
        return counts.value(QStringLiteral("queued"))
            + counts.value(QStringLiteral("running"))
            + counts.value(QStringLiteral("retry_wait"))
            + counts.value(QStringLiteral("partial"))
            + counts.value(QStringLiteral("done"))
            + counts.value(QStringLiteral("failed"))
            + counts.value(QStringLiteral("skipped"))
            + counts.value(QStringLiteral("tombstone"));
    };

    const int articleTotal = totalCount(articleCounts);
    const int articleDone = terminalCount(articleCounts);
    const int commentTotal = totalCount(commentCounts);
    const int commentDone = terminalCount(commentCounts);
    const int totalJobs = articleTotal + commentTotal;
    const int totalDone = articleDone + commentDone;

    result.overallPercent = percentFromRatio(totalDone, totalJobs);

    if (phaseName.startsWith(QStringLiteral("comment"))
        || phaseName.startsWith(QStringLiteral("resume_comment"))) {
        result.phasePercent = percentFromRatio(commentDone, commentTotal);
    } else if (phaseName.startsWith(QStringLiteral("article"))
               || phaseName == QStringLiteral("full_backup")
               || phaseName == QStringLiteral("incremental_backup")
               || phaseName == QStringLiteral("resume_article_backup")
               || phaseName == QStringLiteral("resume_pending")) {
        result.phasePercent = percentFromRatio(articleDone, articleTotal);
    }

    if (!articleBusy && !commentBusy && !seedBusy) {
        if (phaseName == QStringLiteral("comment_backup")
            || phaseName == QStringLiteral("resume_comment_backup")) {
            result.phasePercent = (commentTotal > 0)
                ? percentFromRatio(commentDone, commentTotal)
                : result.phasePercent;
        } else if (phaseName == QStringLiteral("article_backup")
                   || phaseName == QStringLiteral("full_backup")
                   || phaseName == QStringLiteral("incremental_backup")
                   || phaseName == QStringLiteral("resume_article_backup")) {
            result.phasePercent = (articleTotal > 0)
                ? percentFromRatio(articleDone, articleTotal)
                : result.phasePercent;
        }
    }

    return result;
}


QString BackupCoordinator::resumeSummary(int pendingArticles, int pendingComments)
{
    return QStringLiteral("resume pending | article=%1 comment=%2")
        .arg(pendingArticles)
        .arg(pendingComments);
}

QString BackupCoordinator::seedResumeSummary(int nextPageNo, int lastPageNo)
{
    return QStringLiteral("resume seed analyze | next=%1 last=%2")
        .arg(nextPageNo)
        .arg(lastPageNo);
}

BackupCoordinator::CompletionResult BackupCoordinator::seedCompletion(bool success, const QString &summary)
{
    CompletionResult result;
    result.etaText = success ? QStringLiteral("-") : QStringLiteral("stopped");
    result.speedText = success ? QStringLiteral("completed") : QStringLiteral("failed");
    result.stopReason = success ? QStringLiteral("none") : QStringLiteral("failed");
    result.stopSummary = summary;
    result.logLine = summary;
    result.logAsError = !success;
    return result;
}

BackupCoordinator::CompletionResult BackupCoordinator::phaseCompletion(bool success, const QString &summary)
{
    CompletionResult result;
    const bool sessionRecovery = isSessionRecoverySummary(summary);
    result.etaText = success ? QStringLiteral("-")
                             : (sessionRecovery ? QStringLiteral("reauth required")
                                                : QStringLiteral("stopped"));
    result.speedText = success ? QStringLiteral("completed")
                               : (sessionRecovery ? QStringLiteral("재인증 필요")
                                                  : QStringLiteral("failed"));
    result.stopReason = success ? QStringLiteral("none")
                                : (sessionRecovery ? QStringLiteral("session_recovery")
                                                   : QStringLiteral("failed"));
    result.stopSummary = summary;
    result.logLine = summary;
    result.logAsError = !success;
    result.switchToLogin = sessionRecovery;
    return result;
}

BackupCoordinator::CompletionResult BackupCoordinator::userStop(const QString &summary)
{
    CompletionResult result;
    result.etaText = QStringLiteral("stopped");
    result.speedText = QStringLiteral("사용자 중단");
    result.stopReason = QStringLiteral("user_stop");
    result.stopSummary = summary;
    result.logLine = summary;
    return result;
}

BackupCoordinator::CompletionResult BackupCoordinator::articleStopAfterFinish(const QString &summary)
{
    CompletionResult result;
    result.etaText = QStringLiteral("stopped");
    result.speedText = QStringLiteral("사용자 중단");
    result.stopReason = QStringLiteral("user_stop");
    result.stopSummary = QStringLiteral("article 단계 종료 후 사용자 요청으로 중단됨: %1").arg(summary);
    result.logLine = QStringLiteral("article 단계 종료 후 중단: %1").arg(summary);
    return result;
}

QString BackupCoordinator::readOnlySummary(const QString &storageIssue)
{
    return QStringLiteral("storage is read-only: %1").arg(storageIssue);
}

QString BackupCoordinator::verificationBlockedSummary(const QStringList &blockingErrors)
{
    return QStringLiteral("백업 재개 불가: %1").arg(blockingErrors.join(QStringLiteral(", ")));
}

QString BackupCoordinator::noRunningOperationMessage()
{
    return QStringLiteral("중단할 실행 중 작업이 없습니다.");
}

QString BackupCoordinator::busyWarningText(const QString &operationName)
{
    return QStringLiteral("백업 실행 중에는 %1 수행할 수 없습니다.\n먼저 중단 후 정지 완료 상태에서 다시 시도해 주세요.")
        .arg(operationName);
}

QString BackupCoordinator::resetFailureText(const QString &storageIssue)
{
    return QStringLiteral("로컬 백업 데이터를 초기화하지 못했습니다.\n%1")
        .arg(storageIssue.isEmpty() ? QStringLiteral("backup root reset failed") : storageIssue);
}

QString BackupCoordinator::stopRequestSummary()
{
    return QStringLiteral("사용자 중단 요청: 현재 요청 이후 안전하게 정지");
}

QString BackupCoordinator::stopRequestedStatusMessage()
{
    return QStringLiteral("중단 요청을 전달했습니다. 현재 요청을 정리한 뒤 멈춥니다.");
}

QString BackupCoordinator::closeWhileStoppingTitle()
{
    return QStringLiteral("중단 처리 중");
}

QString BackupCoordinator::closeWhileStoppingText()
{
    return QStringLiteral("이미 중단 요청이 전달되었습니다.\n현재 요청 또는 파일 저장을 정리한 뒤 멈춥니다.\n정지 완료 후 다시 종료해 주세요.");
}

QString BackupCoordinator::closeWhileRunningTitle()
{
    return QStringLiteral("백업 실행 중");
}

QString BackupCoordinator::closeWhileRunningText()
{
    return QStringLiteral("백업 작업이 아직 실행 중입니다.\n지금 바로 창을 닫지 않고, 먼저 중단 요청을 보낸 뒤 정지 완료 후 종료하는 편이 안전합니다.\n\n중단 요청을 보내시겠습니까?");
}

QString BackupCoordinator::seedPageUpsertErrorText(const QString &typeName, int pageNo)
{
    return QStringLiteral("seed page DB upsert failed: type=%1 page=%2")
        .arg(typeName)
        .arg(pageNo);
}

QString BackupCoordinator::seedPageStoredLogText(const QString &typeName, int pageNo, int rowCount)
{
    return QStringLiteral("seed page stored: type=%1 page=%2 rows=%3")
        .arg(typeName)
        .arg(pageNo)
        .arg(rowCount);
}

QString BackupCoordinator::seedPageSummaryLogText(const QString &typeName, int pageNo, int itemCount, const QString &parserVersion)
{
    return QStringLiteral("page summary | type=%1 page=%2 items=%3 parser=%4")
        .arg(typeName)
        .arg(pageNo)
        .arg(itemCount)
        .arg(parserVersion);
}

QString BackupCoordinator::articleStoredLogText(const QString &articleSn, int revisionNo, int imageCount)
{
    return QStringLiteral("article revision stored | article=%1 rev=%2 images=%3")
        .arg(articleSn)
        .arg(revisionNo)
        .arg(imageCount);
}

QString BackupCoordinator::commentStoredLogText(const QString &commentSn, int revisionNo)
{
    return QStringLiteral("comment revision stored | comment=%1 rev=%2")
        .arg(commentSn)
        .arg(revisionNo);
}

BackupCoordinator::PhaseSetupResult BackupCoordinator::phaseStart(const QString &phaseName,
                                                                  const QString &resumeSummary,
                                                                  const QString &currentEntity,
                                                                  const QString &currentUrl,
                                                                  const QString &speedText,
                                                                  const QString &etaText,
                                                                  bool estimated)
{
    PhaseSetupResult result;
    result.phaseName = phaseName;
    result.currentEntity = currentEntity;
    result.currentUrl = currentUrl;
    result.etaText = etaText;
    result.speedText = speedText;
    result.resumeSummary = resumeSummary;
    result.estimated = estimated;
    return result;
}

BackupCoordinator::PhaseSetupResult BackupCoordinator::commentTransition(const QString &summary)
{
    return phaseStart(QStringLiteral("comment_backup"),
                      QStringLiteral("article 단계 완료, comment thread 단계로 전환: %1").arg(summary),
                      QStringLiteral("comment"),
                      QStringLiteral("comment_thread"),
                      QStringLiteral("comment phase starting"),
                      QStringLiteral("estimated"),
                      true);
}

BackupCoordinator::PhaseSetupResult BackupCoordinator::storedProgress(const QString &entityLabel,
                                                                      const QString &fetchLabel,
                                                                      const QString &speedText,
                                                                      const QString &etaText)
{
    return phaseStart(QString(), QString(), entityLabel, fetchLabel, speedText, etaText, true);
}

QString BackupCoordinator::verificationHeadline(const BackupVerificationReport &report)
{
    if (!report.blockingErrors.isEmpty()) {
        return QStringLiteral("백업 검증 완료: 재개를 막는 오류가 있습니다.");
    }
    if (report.errorCount > 0) {
        return QStringLiteral("백업 검증 완료: 오류가 발견되었습니다.");
    }
    if (report.warningCount > 0) {
        return QStringLiteral("백업 검증 완료: 경고가 있습니다.");
    }
    return QStringLiteral("백업 검증 완료: 구조적 오류가 없습니다.");
}

QString BackupCoordinator::verificationSummaryText(const BackupVerificationReport &report)
{
    return QStringLiteral(
        "board=%1\n"
        "article seed=%2\n"
        "article revisions=%3\n"
        "comment revisions=%4\n"
        "checked files=%5\n"
        "missing files=%6\n"
        "missing jobs=%7\n"
        "pending jobs=%8\n"
        "failed jobs=%9\n"
        "repair article=%10\n"
        "repair comment-thread=%11\n"
        "warnings=%12\n"
        "errors=%13\n"
        "resume target=%14")
        .arg(report.boardCd)
        .arg(report.articleSeedCount)
        .arg(report.articleRevisionCount)
        .arg(report.commentRevisionCount)
        .arg(report.checkedFileCount)
        .arg(report.missingFileCount)
        .arg(report.missingJobCount)
        .arg(report.pendingJobCount)
        .arg(report.failedJobCount)
        .arg(report.repairArticleKeys.size())
        .arg(report.repairCommentThreadKeys.size())
        .arg(report.warningCount)
        .arg(report.errorCount)
        .arg(report.recommendedResumeTarget);
}

QString BackupCoordinator::verificationQueueApplyText(const BackupVerificationReport &report)
{
    return report.appliedToQueue
        ? QStringLiteral("검증 결과가 queue 에 반영되었습니다.")
        : QStringLiteral("queue 변경은 적용되지 않았습니다.");
}

BackupCoordinator::VerificationDialogSeverity BackupCoordinator::verificationDialogSeverity(const BackupVerificationReport &report)
{
    if (report.errorCount > 0) {
        return VerificationDialogSeverity::Warning;
    }
    if (report.warningCount > 0) {
        return VerificationDialogSeverity::Information;
    }
    return VerificationDialogSeverity::None;
}

QString BackupCoordinator::verificationReportPathText(const QString &reportPath)
{
    return reportPath.isEmpty()
        ? QStringLiteral("검증 리포트 파일은 생성되지 않았습니다.")
        : QStringLiteral("검증 리포트: %1").arg(reportPath);
}

QString BackupCoordinator::verificationDialogText(const BackupVerificationReport &report)
{
    return QStringLiteral("%1\n\n%2\n\n%3\n%4")
        .arg(verificationHeadline(report),
             verificationSummaryText(report),
             verificationQueueApplyText(report),
             verificationReportPathText(report.reportPath));
}

QString BackupCoordinator::verificationLogSummary(const BackupVerificationReport &report)
{
    QString summary = verificationSummaryText(report);
    summary.replace(QLatin1Char('\n'), QStringLiteral(" | "));
    return QStringLiteral("%1 | %2").arg(verificationHeadline(report), summary);
}

QString BackupCoordinator::verificationIssueLogLine(const BackupVerificationIssue &issue)
{
    return QStringLiteral("[%1] %2 %3 - %4")
        .arg(issue.severity, issue.scope, issue.entityKey, issue.message);
}

QStringList BackupCoordinator::verificationDetailLines(const BackupVerificationReport &report, int limit)
{
    QStringList lines;
    const int itemCount = qMin(report.issues.size(), qMax(0, limit));
    for (int index = 0; index < itemCount; ++index) {
        lines.append(verificationIssueLogLine(report.issues.at(index)));
    }
    if (report.issues.size() > itemCount) {
        lines.append(QStringLiteral("... %1 more issue(s) omitted ...").arg(report.issues.size() - itemCount));
    }
    return lines;
}
