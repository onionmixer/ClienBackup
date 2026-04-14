#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

enum class JobStatus {
    Queued,
    Running,
    Sleeping,
    RetryWait,
    Partial,
    Done,
    Failed,
    Skipped,
    Tombstone,
    Cancelled
};

enum class DomainStatus {
    Normal,
    Deleted,
    Forbidden,
    Hidden,
    Partial
};

enum class SessionState {
    Unknown,
    LoggedOut,
    Ready,
    EmailVerificationRequired,
    OtpRequired,
    CaptchaRequired
};

inline QString toString(JobStatus status)
{
    switch (status) {
    case JobStatus::Queued:
        return QStringLiteral("queued");
    case JobStatus::Running:
        return QStringLiteral("running");
    case JobStatus::Sleeping:
        return QStringLiteral("sleeping");
    case JobStatus::RetryWait:
        return QStringLiteral("retry_wait");
    case JobStatus::Partial:
        return QStringLiteral("partial");
    case JobStatus::Done:
        return QStringLiteral("done");
    case JobStatus::Failed:
        return QStringLiteral("failed");
    case JobStatus::Skipped:
        return QStringLiteral("skipped");
    case JobStatus::Tombstone:
        return QStringLiteral("tombstone");
    case JobStatus::Cancelled:
        return QStringLiteral("cancelled");
    }

    return QStringLiteral("unknown");
}

inline QString toString(DomainStatus status)
{
    switch (status) {
    case DomainStatus::Normal:
        return QStringLiteral("normal");
    case DomainStatus::Deleted:
        return QStringLiteral("deleted");
    case DomainStatus::Forbidden:
        return QStringLiteral("forbidden");
    case DomainStatus::Hidden:
        return QStringLiteral("hidden");
    case DomainStatus::Partial:
        return QStringLiteral("partial");
    }

    return QStringLiteral("unknown");
}

inline QString toString(SessionState state)
{
    switch (state) {
    case SessionState::Unknown:
        return QStringLiteral("unknown");
    case SessionState::LoggedOut:
        return QStringLiteral("logged_out");
    case SessionState::Ready:
        return QStringLiteral("ready");
    case SessionState::EmailVerificationRequired:
        return QStringLiteral("email_verification_required");
    case SessionState::OtpRequired:
        return QStringLiteral("otp_required");
    case SessionState::CaptchaRequired:
        return QStringLiteral("captcha_required");
    }

    return QStringLiteral("unknown");
}

struct BackupSettings {
    QString userId;
    QString password;
    bool autoFill = true;
    QString passwordStoreMode = QStringLiteral("plain");

    QString backupRoot;
    QString boardCd = QStringLiteral("park");
    bool includeThreadComments = false;
    bool saveRawHtml = false;
    bool preserveRevisions = true;
    bool saveSensitiveMeta = false;

    int pageDelayMinSec = 3;
    int pageDelayMaxSec = 8;
    int imageDelayMinSec = 1;
    int imageDelayMaxSec = 3;
    int batchSize = 20;
    int batchRestMinSec = 30;
    int batchRestMaxSec = 90;
    int maxRetry = 5;
    int requestTimeoutSec = 120;
    int maxAssetConcurrency = 1;

    bool autoResumeOnStart = false;
    int checkpointIntervalSec = 15;
    int progressSnapshotIntervalSec = 30;
    QString resumeRunningJobsAs = QStringLiteral("retry_wait");
    int retryWaitDefaultSec = 60;

    QString webEngineProfileDir;
    QString cookieExportPath;

    QString authenticatedFetchMode = QStringLiteral("webengine");
    bool logRequestHeaders = false;
};

struct ProgressSnapshot {
    QString phaseName = QStringLiteral("idle");
    QString currentUrl;
    QString currentEntity;

    int discoveredCount = 0;
    int queuedCount = 0;
    int runningCount = 0;
    int retryWaitCount = 0;
    int partialCount = 0;
    int doneCount = 0;
    int failedCount = 0;
    int skippedCount = 0;
    int tombstoneCount = 0;

    bool estimated = true;
    int overallPercent = 0;
    int phasePercent = 0;
    QString etaText = QStringLiteral("-");
    QString speedText = QStringLiteral("-");

    QDateTime checkpointAt;
    QDateTime autoSavedAt;
};

struct ResumeState {
    QDateTime lastCheckpointAt;
    QDateTime lastResumeAt;
    QString lastStopReason = QStringLiteral("-");
    QString resumeSummary = QStringLiteral("이전 작업 없음");
};

struct ProgressCountsSummary {
    int discovered = 0;
    int queued = 0;
    int running = 0;
    int retryWait = 0;
    int partial = 0;
    int done = 0;
    int failed = 0;
    int skipped = 0;
    int tombstone = 0;
};

enum class ResponseClass {
    Unknown,
    NormalHtml,
    CommentFragment,
    EmptyFragment,
    ForbiddenErrorPage,
    ServiceErrorPage,
    LoginPage,
    EmailVerificationRequiredPage,
    OtpRequiredPage,
    CaptchaRequiredPage
};

inline QString toString(ResponseClass responseClass)
{
    switch (responseClass) {
    case ResponseClass::Unknown:
        return QStringLiteral("unknown");
    case ResponseClass::NormalHtml:
        return QStringLiteral("normal_html");
    case ResponseClass::CommentFragment:
        return QStringLiteral("comment_fragment");
    case ResponseClass::EmptyFragment:
        return QStringLiteral("empty_fragment");
    case ResponseClass::ForbiddenErrorPage:
        return QStringLiteral("forbidden_error_page");
    case ResponseClass::ServiceErrorPage:
        return QStringLiteral("service_error_page");
    case ResponseClass::LoginPage:
        return QStringLiteral("login_page");
    case ResponseClass::EmailVerificationRequiredPage:
        return QStringLiteral("email_verification_required_page");
    case ResponseClass::OtpRequiredPage:
        return QStringLiteral("otp_required_page");
    case ResponseClass::CaptchaRequiredPage:
        return QStringLiteral("captcha_required_page");
    }

    return QStringLiteral("unknown");
}

struct ResponseClassification {
    ResponseClass responseClass = ResponseClass::Unknown;
    QString reasonCode;
    QString errorTitle;
    QString errorInfo;
    bool tombstoneCandidate = false;
};

enum class SeedPageType {
    Articles,
    Comments
};

inline QString toString(SeedPageType type)
{
    switch (type) {
    case SeedPageType::Articles:
        return QStringLiteral("articles");
    case SeedPageType::Comments:
        return QStringLiteral("comments");
    }

    return QStringLiteral("unknown");
}

struct SeedRowRecord {
    SeedPageType type = SeedPageType::Articles;
    QString title;
    QString authorDisplay;
    QString sourceUrl;
    QString canonicalUrl;
    QString boardCd;
    QString articleSn;
    QString commentSn;
    QString timestampText;
    QDateTime createdAt;
    bool tombstone = false;
    bool missingHref = false;
};

struct SeedPageSnapshot {
    QString parserVersion;
    SeedPageType type = SeedPageType::Articles;
    int pageNo = 0;
    int entryCount = 0;
    int lastPageNo = 0;
    bool hasNextPage = false;
    QList<SeedRowRecord> entries;
};

struct BrowseRecord {
    QString recordKey;
    QString entityType;
    QString boardCd;
    QString title;
    QString authorDisplay;
    QString articleSn;
    QString commentSn;
    QString sourceUrl;
    QString canonicalUrl;
    QString parserVersion;
    QString statusText;
    QString jobStatus;
    QString articleJobStatus;
    QString commentThreadJobStatus;
    QString timestampText;
    QString pageType;
    int pageNo = 0;
    bool tombstone = false;
    bool missingHref = false;
    QDateTime createdAt;
    QDateTime fetchedAt;
    QDateTime jobUpdatedAt;
    QString bodyText;
    QString localJsonPath;
    QString localHtmlPath;
    int imageCount = 0;
    int mediaCount = 0;
    int commentCountExpected = -1;
    int currentRevisionNo = 0;
    int latestRevisionNo = 0;
};

struct JobStatusCountRecord {
    QString jobType;
    QString status;
    int count = 0;
};

struct JobQueueRecord {
    int jobId = 0;
    QString jobType;
    QString status;
    QString entityKey;
    QString payloadJson;
    QDateTime createdAt;
    QDateTime updatedAt;
};

struct ArticleImageRecord {
    QString originalUrl;
    QString canonicalUrl;
    QString token;
    QString localRelativePath;
    QString localFilePath;
    QString contentType;
};

struct CommentMediaRecord {
    QString mediaKind;
    QString originalUrl;
    QString canonicalUrl;
    QString token;
    QString localRelativePath;
    QString localFilePath;
    QString contentType;

    QString alternateUrl;
    QString alternateCanonicalUrl;
    QString alternateLocalRelativePath;
    QString alternateLocalFilePath;
    QString alternateContentType;

    QString posterUrl;
    QString posterCanonicalUrl;
    QString posterLocalRelativePath;
    QString posterLocalFilePath;
    QString posterContentType;
};

struct ArticleDetailRecord {
    QString articleSn;
    QString boardCd;
    QString title;
    QString authorDisplay;
    QString sourceUrl;
    QString canonicalUrl;
    QString parserVersion;
    QString createdAtText;
    QDateTime createdAt;
    QDateTime fetchedAt;
    QString bodyHtml;
    QString bodyText;
    QList<ArticleImageRecord> images;
    int commentCountExpected = -1;
    int detailCommentRowsObserved = -1;
    bool tombstone = false;
    QString tombstoneReason;
};

struct CommentDetailRecord {
    QString articleSn;
    QString commentSn;
    QString boardCd;
    QString authorDisplay;
    QString sourceUrl;
    QString canonicalUrl;
    QString parserVersion;
    QString createdAtText;
    QString updatedAtText;
    QDateTime createdAt;
    QDateTime updatedAt;
    QDateTime fetchedAt;
    QString bodyHtml;
    QString bodyText;
    QList<ArticleImageRecord> images;
    QList<CommentMediaRecord> media;
    bool tombstone = false;
    QString tombstoneReason;
};

struct BackupVerificationIssue {
    QString severity;
    QString scope;
    QString entityKey;
    QString message;
};

struct BackupRepairAction {
    QString jobType;
    QString entityKey;
    QString targetStatus;
    QString repairReason;
};

struct FailedRetrySkippedItem {
    QString jobType;
    QString entityKey;
    QString reason;
};

struct FailedRetryResult {
    int foundFailedCount = 0;
    int requeuedArticleCount = 0;
    int requeuedCommentCount = 0;
    int skippedCount = 0;
    bool startedIncremental = false;
    QStringList requeuedArticleKeys;
    QStringList requeuedCommentKeys;
    QList<FailedRetrySkippedItem> skipped;
};

struct BackupVerificationReport {
    QDateTime verifiedAt;
    QString boardCd;
    QString reportPath;
    QString reportSchemaVersion;
    QString sourceSnapshotHash;
    QString recommendedResumeTarget;
    bool stale = false;
    bool appliedToQueue = false;
    QDateTime appliedToQueueAt;
    int articleSeedCount = 0;
    int articleRevisionCount = 0;
    int commentRevisionCount = 0;
    int checkedFileCount = 0;
    int missingFileCount = 0;
    int missingJobCount = 0;
    int pendingJobCount = 0;
    int failedJobCount = 0;
    int inconsistencyCount = 0;
    int warningCount = 0;
    int errorCount = 0;
    QStringList repairArticleKeys;
    QStringList repairCommentThreadKeys;
    QStringList blockingErrors;
    QList<BackupRepairAction> appliedRepairActions;
    QList<BackupVerificationIssue> issues;
};
