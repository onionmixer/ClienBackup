#pragma once

#include "core/BackupTypes.h"

#include <QObject>
#include <QSqlDatabase>
#include <QString>

class BrowseRepository;
class JobRepository;
class SeedRepository;
class RevisionRepository;
class VerificationService;

class StorageManager : public QObject
{
    Q_OBJECT

public:
    explicit StorageManager(QObject *parent = nullptr);
    ~StorageManager() override;

    QString backupRoot() const;
    QString dbPath() const;
    QString requestLogPath() const;
    QString errorLogPath() const;
    QString manifestPath() const;
    QString verificationReportPath() const;
    QString progressSnapshotPath() const;
    QString resumeStatePath() const;
    QString fixturesRootPath() const;
    bool isReadOnly() const;
    QString storageIssue() const;
    QString storageModeSummary() const;
    ProgressCountsSummary progressCounts() const;
    bool hasIncompleteSeedAnalysis() const;
    int nextSeedAnalysisPageNo() const;
    int lastSeedAnalysisPageNo() const;

public slots:
    void applySettings(const BackupSettings &settings);
    bool ensureBackupDirectories() const;
    bool initializeDatabase();
    bool saveProgressSnapshot(const ProgressSnapshot &snapshot) const;
    bool loadProgressSnapshot(ProgressSnapshot *snapshot) const;
    bool saveResumeState(const ResumeState &state) const;
    bool loadResumeState(ResumeState *state) const;
    bool resetBackupData();
    bool saveCrawlState(const QString &key, const QString &value) const;
    QString loadCrawlState(const QString &key) const;
    bool clearCrawlState(const QString &key) const;
    bool cleanupLegacyOwnCommentSeedData();
    bool appendLogEvent(const QString &source, const QString &level, const QString &message) const;
    bool clearRequestLog() const;
    bool clearErrorLog() const;
    bool archiveFixture(const QString &source,
                        const QString &url,
                        ResponseClass responseClass,
                        const QString &body,
                        const QString &expectedParserVersion,
                        const QString &note = QString()) const;
    int pendingJobCount(const QString &jobType) const;
    QList<JobStatusCountRecord> jobStatusCounts() const;
    QList<JobQueueRecord> recentJobs(int limit = 100, bool pendingOnly = false) const;
    FailedRetryResult retryFailedJobs(bool includeUnknownReason = false);
    bool recoverInterruptedJobs(const QString &resumeRunningJobsAs) const;
    bool setJobStatus(const QString &jobType,
                      const QString &entityKey,
                      const QString &status,
                      const QString &payloadJson = QString()) const;
    bool setSeedStatus(const QString &recordKey, const QString &statusText) const;
    bool upsertSeedPage(const SeedPageSnapshot &snapshot);
    QList<BrowseRecord> articleSeedRecords(bool onlyPending) const;
    QList<BrowseRecord> articleFailedRetryRecords(const QStringList &recordKeys) const;
    bool saveArticleRevision(const ArticleDetailRecord &detail, int *revisionNo = nullptr, int preferredRevisionNo = 0);
    QList<BrowseRecord> commentSourceArticleRecords(bool onlyPending) const;
    QList<BrowseRecord> commentFailedRetryRecords(const QStringList &recordKeys) const;
    int nextCommentRevisionNo(const QString &commentSn) const;
    bool saveCommentRevision(const CommentDetailRecord &detail, int *revisionNo = nullptr);
    QList<BrowseRecord> browseRecords(const QString &typeFilter,
                                      const QString &searchText,
                                      const QString &jobStatusFilter = QStringLiteral("all"),
                                      const QString &sortOrder = QStringLiteral("created_desc")) const;
    BrowseRecord browseRecord(const QString &recordKey, int revisionNo = 0) const;
    QList<int> revisionNumbers(const QString &recordKey) const;
    QList<BrowseRecord> browseThreadCommentsByArticle(const QString &articleSn,
                                                      const QString &sortOrder = QStringLiteral("created_asc")) const;
    BackupVerificationReport verifyLocalBackup(bool applyRepairQueue = false);

signals:
    void pathsChanged();
    void browseDataChanged();
    void storageChanged();

private:
    BrowseRepository browseRepository() const;
    JobRepository jobRepository() const;
    SeedRepository seedRepository() const;
    RevisionRepository revisionRepository() const;
    VerificationService verificationService() const;
    void notifyStorageChanged() const;
    void notifyBrowseAndStorageChanged() const;
    bool clearLogFile(const QString &path) const;
    bool writeJsonFile(const QString &path, const QJsonObject &json) const;
    bool loadJsonObject(const QString &path, QJsonObject *json) const;
    bool ensureDatabaseOpen() const;
    bool writeManifest() const;
    void resetDatabaseConnection() const;
    QString sanitizeFixtureBody(const QString &body) const;
    QString currentVerificationSourceSnapshotHash() const;
    QString articleRevisionDir(const QString &articleSn, int revisionNo) const;
    QString articleJsonPath(const QString &articleSn, int revisionNo) const;
    QString articleHtmlPath(const QString &articleSn, int revisionNo) const;
    QString commentRevisionDir(const QString &commentSn, int revisionNo) const;
    QString commentJsonPath(const QString &commentSn, int revisionNo) const;
    QString commentHtmlPath(const QString &commentSn, int revisionNo) const;

    QString m_backupRoot;
    QString m_connectionName;
    BackupSettings m_settings;
    mutable bool m_readOnly = false;
    mutable QString m_storageIssue;
};
