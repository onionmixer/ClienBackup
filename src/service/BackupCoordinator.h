#pragma once

#include "core/BackupTypes.h"

#include <QString>
#include <QStringList>

class BackupCoordinator
{
public:
    struct PhaseProgressResult {
        int overallPercent = 0;
        int phasePercent = 0;
    };

    struct CompletionResult {
        QString etaText;
        QString speedText;
        QString stopReason;
        QString stopSummary;
        QString logLine;
        bool logAsError = false;
        bool switchToLogin = false;
    };

    struct PhaseSetupResult {
        QString phaseName;
        QString currentEntity;
        QString currentUrl;
        QString etaText;
        QString speedText;
        QString resumeSummary;
        bool estimated = true;
    };

    enum class ResumeTarget {
        None,
        Seed,
        Article,
        Comment
    };

    enum class VerificationDialogSeverity {
        None,
        Information,
        Warning
    };

    static bool isSessionRecoverySummary(const QString &summary);
    static ResumeTarget preferredResumeTarget(const QString &phaseName,
                                              const QString &verificationRecommendedTarget,
                                              bool hasIncompleteSeedAnalysis,
                                              int pendingArticles,
                                              int pendingComments);
    static int percentFromRatio(int processed, int total);
    static PhaseProgressResult progressFromState(const QString &phaseName,
                                                 bool seedBusy,
                                                 bool articleBusy,
                                                 bool commentBusy,
                                                 bool hasIncompleteSeedAnalysis,
                                                 int nextSeedPageNo,
                                                 int lastSeedPageNo,
                                                 const QList<JobStatusCountRecord> &jobStatusCounts,
                                                 int currentOverallPercent,
                                                 int currentPhasePercent);
    static QString resumeSummary(int pendingArticles, int pendingComments);
    static QString seedResumeSummary(int nextPageNo, int lastPageNo);
    static CompletionResult seedCompletion(bool success, const QString &summary);
    static CompletionResult phaseCompletion(bool success, const QString &summary);
    static CompletionResult userStop(const QString &summary);
    static CompletionResult articleStopAfterFinish(const QString &summary);
    static QString readOnlySummary(const QString &storageIssue);
    static QString verificationBlockedSummary(const QStringList &blockingErrors);
    static QString noRunningOperationMessage();
    static QString busyWarningText(const QString &operationName);
    static QString resetFailureText(const QString &storageIssue);
    static QString stopRequestSummary();
    static QString stopRequestedStatusMessage();
    static QString closeWhileStoppingTitle();
    static QString closeWhileStoppingText();
    static QString closeWhileRunningTitle();
    static QString closeWhileRunningText();
    static QString seedPageUpsertErrorText(const QString &typeName, int pageNo);
    static QString seedPageStoredLogText(const QString &typeName, int pageNo, int rowCount);
    static QString seedPageSummaryLogText(const QString &typeName, int pageNo, int itemCount, const QString &parserVersion);
    static QString articleStoredLogText(const QString &articleSn, int revisionNo, int imageCount);
    static QString commentStoredLogText(const QString &commentSn, int revisionNo);
    static PhaseSetupResult phaseStart(const QString &phaseName,
                                       const QString &resumeSummary,
                                       const QString &currentEntity,
                                       const QString &currentUrl,
                                       const QString &speedText = QStringLiteral("대기 중"),
                                       const QString &etaText = QStringLiteral("estimated"),
                                       bool estimated = true);
    static PhaseSetupResult commentTransition(const QString &summary);
    static PhaseSetupResult storedProgress(const QString &entityLabel,
                                           const QString &fetchLabel,
                                           const QString &speedText,
                                           const QString &etaText = QStringLiteral("estimated"));
    static QString verificationHeadline(const BackupVerificationReport &report);
    static QString verificationSummaryText(const BackupVerificationReport &report);
    static QString verificationQueueApplyText(const BackupVerificationReport &report);
    static VerificationDialogSeverity verificationDialogSeverity(const BackupVerificationReport &report);
    static QString verificationReportPathText(const QString &reportPath);
    static QString verificationDialogText(const BackupVerificationReport &report);
    static QString verificationLogSummary(const BackupVerificationReport &report);
    static QString verificationIssueLogLine(const BackupVerificationIssue &issue);
    static QStringList verificationDetailLines(const BackupVerificationReport &report, int limit = 30);
};
