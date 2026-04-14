#include "core/StorageManager.h"

#include "core/AppPaths.h"
#include "core/BackupStateResolver.h"
#include "core/FailureReasonPolicy.h"
#include "core/RecordKey.h"
#include "repository/BrowseRepository.h"
#include "repository/JobRepository.h"
#include "repository/SeedRepository.h"
#include "repository/RevisionRepository.h"
#include "service/VerificationService.h"

#include "parser/article/2026_04_13/ArticleDetailParser.h"
#include "parser/comment/2026_04_13/CommentFragmentParser.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QSet>
#include <QSaveFile>

namespace {
constexpr int kCurrentSchemaVersion = 4;
const char kCurrentBackupRootVersion[] = "2026.04.13-c";

QString toIsoString(const QDateTime &value)
{
    return value.isValid() ? value.toString(Qt::ISODateWithMs) : QString();
}

QDateTime fromIsoString(const QJsonValue &value)
{
    return QDateTime::fromString(value.toString(), Qt::ISODateWithMs);
}

QDateTime fromSqlDate(const QVariant &value)
{
    return QDateTime::fromString(value.toString(), Qt::ISODateWithMs);
}

QString makeRecordKey(const SeedRowRecord &row)
{
    return RecordKey::fromSeedRow(row);
}

bool columnExists(QSqlDatabase &db, const QString &tableName, const QString &columnName)
{
    QSqlQuery query(db);
    if (!query.exec(QStringLiteral("PRAGMA table_info(%1)").arg(tableName))) {
        return false;
    }

    while (query.next()) {
        if (query.value(1).toString() == columnName) {
            return true;
        }
    }
    return false;
}

struct BackupRootVersionParts {
    bool valid = false;
    int year = 0;
    int month = 0;
    int day = 0;
    QString suffix;
};

BackupRootVersionParts parseBackupRootVersion(const QString &value)
{
    const QRegularExpression rx(QStringLiteral(R"rx(^(\d{4})\.(\d{2})\.(\d{2})(?:-([A-Za-z0-9]+))?$)rx"));
    const QRegularExpressionMatch match = rx.match(value.trimmed());
    if (!match.hasMatch()) {
        return {};
    }

    BackupRootVersionParts parts;
    parts.valid = true;
    parts.year = match.captured(1).toInt();
    parts.month = match.captured(2).toInt();
    parts.day = match.captured(3).toInt();
    parts.suffix = match.captured(4).toLower();
    return parts;
}

int compareBackupRootVersion(const QString &lhs, const QString &rhs)
{
    const BackupRootVersionParts left = parseBackupRootVersion(lhs);
    const BackupRootVersionParts right = parseBackupRootVersion(rhs);
    if (!left.valid || !right.valid) {
        return QString::compare(lhs, rhs, Qt::CaseInsensitive);
    }
    if (left.year != right.year) {
        return left.year < right.year ? -1 : 1;
    }
    if (left.month != right.month) {
        return left.month < right.month ? -1 : 1;
    }
    if (left.day != right.day) {
        return left.day < right.day ? -1 : 1;
    }
    return QString::compare(left.suffix, right.suffix, Qt::CaseInsensitive);
}

QString readManifestBackupRootVersion(const QString &manifestFilePath)
{
    QFile manifestFile(manifestFilePath);
    if (!manifestFile.exists() || !manifestFile.open(QIODevice::ReadOnly)) {
        return QString();
    }

    const QJsonDocument manifestDoc = QJsonDocument::fromJson(manifestFile.readAll());
    if (!manifestDoc.isObject()) {
        return QString();
    }
    return manifestDoc.object().value(QStringLiteral("backup_root_version")).toString();
}

int readSchemaVersionDirect(const QString &databasePath)
{
    if (!QFileInfo::exists(databasePath)) {
        return 0;
    }

    const QString connectionName = QStringLiteral("clien_backup_schema_probe_%1")
                                       .arg(reinterpret_cast<quintptr>(&databasePath));
    int version = -1;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        db.setDatabaseName(databasePath);
        if (db.open()) {
            QSqlQuery query(db);
            if (query.exec(QStringLiteral("PRAGMA user_version")) && query.next()) {
                version = query.value(0).toInt();
            }
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return version;
}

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

    if (severity == QStringLiteral("error")) {
        report->errorCount += 1;
    } else {
        report->warningCount += 1;
    }
}

QString mergedRepairPayload(const QString &existingPayload,
                            const QString &repairReason,
                            const QDateTime &verifiedAt)
{
    QJsonObject object;
    if (!existingPayload.trimmed().isEmpty()) {
        const QJsonDocument existingDoc = QJsonDocument::fromJson(existingPayload.toUtf8());
        if (existingDoc.isObject()) {
            object = existingDoc.object();
        }
    }
    object.insert(QStringLiteral("repair_reason"), repairReason);
    object.insert(QStringLiteral("verified_at"), verifiedAt.toString(Qt::ISODateWithMs));
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

QString mergedManualRetryPayload(const QString &existingPayload,
                                 const QDateTime &queuedAt)
{
    QJsonObject object;
    if (!existingPayload.trimmed().isEmpty()) {
        const QJsonDocument existingDoc = QJsonDocument::fromJson(existingPayload.toUtf8());
        if (existingDoc.isObject()) {
            object = existingDoc.object();
        }
    }

    object.insert(QStringLiteral("manual_retry_requested"), true);
    object.insert(QStringLiteral("manual_retry_source"), QStringLiteral("failed_retry_button"));
    object.insert(QStringLiteral("manual_retry_requested_at"), queuedAt.toString(Qt::ISODateWithMs));
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}
}

StorageManager::StorageManager(QObject *parent)
    : QObject(parent)
    , m_backupRoot(AppPaths::defaultBackupRoot())
    , m_connectionName(QStringLiteral("clien_backup_storage"))
{
    m_settings.backupRoot = m_backupRoot;
}

StorageManager::~StorageManager()
{
    if (QSqlDatabase::contains(m_connectionName)) {
        QSqlDatabase db = QSqlDatabase::database(m_connectionName);
        if (db.isOpen()) {
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(m_connectionName);
}

QString StorageManager::backupRoot() const
{
    return m_backupRoot;
}

QString StorageManager::dbPath() const
{
    return m_backupRoot + QStringLiteral("/state/backup.db");
}

QString StorageManager::requestLogPath() const
{
    return m_backupRoot + QStringLiteral("/state/request_log.ndjson");
}

QString StorageManager::errorLogPath() const
{
    return m_backupRoot + QStringLiteral("/state/error_log.ndjson");
}

QString StorageManager::manifestPath() const
{
    return m_backupRoot + QStringLiteral("/manifest.json");
}

QString StorageManager::verificationReportPath() const
{
    return m_backupRoot + QStringLiteral("/state/verification_report.json");
}

QString StorageManager::progressSnapshotPath() const
{
    return m_backupRoot + QStringLiteral("/state/progress_snapshot.json");
}

QString StorageManager::resumeStatePath() const
{
    return m_backupRoot + QStringLiteral("/state/resume_state.json");
}

QString StorageManager::fixturesRootPath() const
{
    return m_backupRoot + QStringLiteral("/fixtures");
}

bool StorageManager::isReadOnly() const
{
    return m_readOnly;
}

QString StorageManager::storageIssue() const
{
    return m_storageIssue;
}

QString StorageManager::storageModeSummary() const
{
    if (m_readOnly) {
        return m_storageIssue.isEmpty()
            ? QStringLiteral("read-only")
            : QStringLiteral("read-only: %1").arg(m_storageIssue);
    }
    return QStringLiteral("read-write");
}

ProgressCountsSummary StorageManager::progressCounts() const
{
    ProgressCountsSummary summary;
    if (!ensureDatabaseOpen()) {
        return summary;
    }

    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery discoveredQuery(db);
    discoveredQuery.prepare(QStringLiteral(
        "SELECT COUNT(*) "
        "FROM job_queue jq "
        "JOIN seed_items s ON s.record_key=jq.entity_key "
        "WHERE s.board_cd=:board_cd "
        "AND (jq.job_type='article' OR (jq.job_type='comment' AND jq.entity_key LIKE 'article:%'))"));
    discoveredQuery.bindValue(QStringLiteral(":board_cd"), m_settings.boardCd);
    if (discoveredQuery.exec() && discoveredQuery.next()) {
        summary.discovered = discoveredQuery.value(0).toInt();
    }

    QSqlQuery statusQuery(db);
    statusQuery.prepare(QStringLiteral(
        "SELECT jq.status, COUNT(*) "
        "FROM job_queue jq "
        "JOIN seed_items s ON s.record_key=jq.entity_key "
        "WHERE s.board_cd=:board_cd "
        "AND (jq.job_type='article' OR (jq.job_type='comment' AND jq.entity_key LIKE 'article:%')) "
        "GROUP BY jq.status"));
    statusQuery.bindValue(QStringLiteral(":board_cd"), m_settings.boardCd);
    if (!statusQuery.exec()) {
        return summary;
    }

    while (statusQuery.next()) {
        const QString status = statusQuery.value(0).toString();
        const int count = statusQuery.value(1).toInt();
        if (status == QStringLiteral("queued")) {
            summary.queued += count;
        } else if (status == QStringLiteral("running")) {
            summary.running += count;
        } else if (status == QStringLiteral("retry_wait")) {
            summary.retryWait += count;
        } else if (status == QStringLiteral("partial")) {
            summary.partial += count;
        } else if (status == QStringLiteral("done")) {
            summary.done += count;
        } else if (status == QStringLiteral("failed")) {
            summary.failed += count;
        } else if (status == QStringLiteral("skipped")) {
            summary.skipped += count;
        } else if (status == QStringLiteral("tombstone")) {
            summary.tombstone += count;
        }
    }

    return summary;
}

bool StorageManager::hasIncompleteSeedAnalysis() const
{
    const int nextPageNo = loadCrawlState(QStringLiteral("seed/articles/next_page_no")).toInt();
    const int lastPageNo = loadCrawlState(QStringLiteral("seed/articles/last_page_no")).toInt();
    return nextPageNo > 0 && lastPageNo >= nextPageNo;
}

int StorageManager::nextSeedAnalysisPageNo() const
{
    return qMax(0, loadCrawlState(QStringLiteral("seed/articles/next_page_no")).toInt());
}

int StorageManager::lastSeedAnalysisPageNo() const
{
    return qMax(0, loadCrawlState(QStringLiteral("seed/articles/last_page_no")).toInt());
}

void StorageManager::applySettings(const BackupSettings &settings)
{
    m_settings = settings;
    m_backupRoot = settings.backupRoot;
    ensureBackupDirectories();
    initializeDatabase();
    writeManifest();
    emit pathsChanged();
    notifyBrowseAndStorageChanged();
}

bool StorageManager::ensureBackupDirectories() const
{
    return QDir().mkpath(m_backupRoot + QStringLiteral("/config"))
        && QDir().mkpath(m_backupRoot + QStringLiteral("/state"))
        && QDir().mkpath(m_backupRoot + QStringLiteral("/raw/html"))
        && QDir().mkpath(m_backupRoot + QStringLiteral("/articles"))
        && QDir().mkpath(m_backupRoot + QStringLiteral("/comments"))
        && QDir().mkpath(m_backupRoot + QStringLiteral("/logs"));
}

bool StorageManager::initializeDatabase()
{
    m_readOnly = false;
    m_storageIssue.clear();

    const QString existingBackupRootVersion = readManifestBackupRootVersion(manifestPath());
    if (!existingBackupRootVersion.isEmpty()
        && compareBackupRootVersion(existingBackupRootVersion, QString::fromLatin1(kCurrentBackupRootVersion)) > 0) {
        m_readOnly = true;
        m_storageIssue = QStringLiteral("backup root version %1 > supported %2")
                             .arg(existingBackupRootVersion, QString::fromLatin1(kCurrentBackupRootVersion));
        resetDatabaseConnection();
        const bool openOk = QFileInfo::exists(dbPath()) && ensureDatabaseOpen();
        notifyStorageChanged();
        return openOk;
    }

    const int existingSchemaVersion = readSchemaVersionDirect(dbPath());
    if (existingSchemaVersion > kCurrentSchemaVersion) {
        m_readOnly = true;
        m_storageIssue = QStringLiteral("db schema version %1 > supported %2")
                             .arg(existingSchemaVersion)
                             .arg(kCurrentSchemaVersion);
        resetDatabaseConnection();
        const bool openOk = ensureDatabaseOpen();
        notifyStorageChanged();
        return openOk;
    }

    if (!ensureDatabaseOpen()) {
        if (QFileInfo::exists(dbPath())) {
            m_readOnly = true;
            m_storageIssue = QStringLiteral("database write-open failed, fallback to read-only");
            resetDatabaseConnection();
            const bool openOk = ensureDatabaseOpen();
            notifyStorageChanged();
            return openOk;
        }
        return false;
    }

    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.exec(QStringLiteral("PRAGMA user_version=%1").arg(kCurrentSchemaVersion));

    const bool seedOk = query.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS seed_items ("
        "record_key TEXT PRIMARY KEY,"
        "entity_type TEXT NOT NULL,"
        "page_type TEXT NOT NULL,"
        "page_no INTEGER NOT NULL,"
        "board_cd TEXT,"
        "article_sn TEXT,"
        "comment_sn TEXT,"
        "title TEXT,"
        "author_display TEXT,"
        "source_url TEXT,"
        "canonical_url TEXT,"
        "status_text TEXT,"
        "timestamp_text TEXT,"
        "created_at TEXT,"
        "fetched_at TEXT,"
        "parser_version TEXT,"
        "tombstone INTEGER NOT NULL DEFAULT 0,"
        "missing_href INTEGER NOT NULL DEFAULT 0"
        ")"));

    const bool jobOk = query.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS job_queue ("
        "job_id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "job_type TEXT NOT NULL,"
        "status TEXT NOT NULL,"
        "entity_key TEXT,"
        "payload_json TEXT,"
        "created_at TEXT NOT NULL,"
        "updated_at TEXT NOT NULL"
        ")"));
    const bool jobIndexOk = query.exec(QStringLiteral(
        "CREATE UNIQUE INDEX IF NOT EXISTS idx_job_queue_type_key "
        "ON job_queue(job_type, entity_key)"));

    const bool articleOk = query.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS article_revisions ("
        "article_sn TEXT NOT NULL,"
        "revision_no INTEGER NOT NULL,"
        "board_cd TEXT,"
        "title TEXT,"
        "author_display TEXT,"
        "source_url TEXT,"
        "canonical_url TEXT,"
        "created_at TEXT,"
        "created_at_text TEXT,"
        "fetched_at TEXT NOT NULL,"
        "parser_version TEXT,"
        "body_text TEXT,"
        "local_json_path TEXT,"
        "local_html_path TEXT,"
        "image_count INTEGER NOT NULL DEFAULT 0,"
        "comment_count_expected INTEGER,"
        "detail_comment_rows_observed INTEGER,"
        "PRIMARY KEY(article_sn, revision_no)"
        ")"));

    const bool commentOk = query.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS comment_revisions ("
        "comment_sn TEXT NOT NULL,"
        "revision_no INTEGER NOT NULL,"
        "article_sn TEXT,"
        "board_cd TEXT,"
        "author_display TEXT,"
        "source_url TEXT,"
        "canonical_url TEXT,"
        "created_at TEXT,"
        "updated_at TEXT,"
        "created_at_text TEXT,"
        "updated_at_text TEXT,"
        "fetched_at TEXT NOT NULL,"
        "parser_version TEXT,"
        "body_text TEXT,"
        "local_json_path TEXT,"
        "local_html_path TEXT,"
        "image_count INTEGER NOT NULL DEFAULT 0,"
        "media_count INTEGER NOT NULL DEFAULT 0,"
        "PRIMARY KEY(comment_sn, revision_no)"
        ")"));
    const bool crawlStateOk = query.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS crawl_state ("
        "state_key TEXT PRIMARY KEY,"
        "state_value TEXT,"
        "updated_at TEXT NOT NULL"
        ")"));
    bool commentImageColumnOk = true;
    bool seedAuthorColumnOk = true;
    if (seedOk && !columnExists(db, QStringLiteral("seed_items"), QStringLiteral("author_display"))) {
        seedAuthorColumnOk = query.exec(QStringLiteral(
            "ALTER TABLE seed_items ADD COLUMN author_display TEXT"));
    }
    bool articleAuthorColumnOk = true;
    if (articleOk && !columnExists(db, QStringLiteral("article_revisions"), QStringLiteral("author_display"))) {
        articleAuthorColumnOk = query.exec(QStringLiteral(
            "ALTER TABLE article_revisions ADD COLUMN author_display TEXT"));
    }
    bool commentAuthorColumnOk = true;
    if (commentOk && !columnExists(db, QStringLiteral("comment_revisions"), QStringLiteral("author_display"))) {
        commentAuthorColumnOk = query.exec(QStringLiteral(
            "ALTER TABLE comment_revisions ADD COLUMN author_display TEXT"));
    }
    if (commentOk && !columnExists(db, QStringLiteral("comment_revisions"), QStringLiteral("image_count"))) {
        commentImageColumnOk = query.exec(QStringLiteral(
            "ALTER TABLE comment_revisions ADD COLUMN image_count INTEGER NOT NULL DEFAULT 0"));
    }
    bool commentMediaColumnOk = true;
    if (commentOk && !columnExists(db, QStringLiteral("comment_revisions"), QStringLiteral("media_count"))) {
        commentMediaColumnOk = query.exec(QStringLiteral(
            "ALTER TABLE comment_revisions ADD COLUMN media_count INTEGER NOT NULL DEFAULT 0"));
    }
    bool commentHtmlColumnOk = true;
    if (commentOk && !columnExists(db, QStringLiteral("comment_revisions"), QStringLiteral("local_html_path"))) {
        commentHtmlColumnOk = query.exec(QStringLiteral(
            "ALTER TABLE comment_revisions ADD COLUMN local_html_path TEXT"));
    }
    bool articleCommentCountColumnOk = true;
    if (articleOk && !columnExists(db, QStringLiteral("article_revisions"), QStringLiteral("comment_count_expected"))) {
        articleCommentCountColumnOk = query.exec(QStringLiteral(
            "ALTER TABLE article_revisions ADD COLUMN comment_count_expected INTEGER"));
    }
    bool articleCommentRowsObservedColumnOk = true;
    if (articleOk && !columnExists(db, QStringLiteral("article_revisions"), QStringLiteral("detail_comment_rows_observed"))) {
        articleCommentRowsObservedColumnOk = query.exec(QStringLiteral(
            "ALTER TABLE article_revisions ADD COLUMN detail_comment_rows_observed INTEGER"));
    }

    const bool ok = seedOk && jobOk && jobIndexOk && articleOk && commentOk && crawlStateOk
        && seedAuthorColumnOk && articleAuthorColumnOk && commentAuthorColumnOk
        && commentImageColumnOk && commentMediaColumnOk && commentHtmlColumnOk
        && articleCommentCountColumnOk && articleCommentRowsObservedColumnOk;
    if (ok) {
        cleanupLegacyOwnCommentSeedData();
        writeManifest();
    }
    return ok;
}

bool StorageManager::saveProgressSnapshot(const ProgressSnapshot &snapshot) const
{
    if (m_readOnly) {
        return false;
    }
    ensureBackupDirectories();

    QJsonObject json;
    json.insert(QStringLiteral("phase_name"), snapshot.phaseName);
    json.insert(QStringLiteral("current_url"), snapshot.currentUrl);
    json.insert(QStringLiteral("current_entity"), snapshot.currentEntity);
    json.insert(QStringLiteral("discovered_count"), snapshot.discoveredCount);
    json.insert(QStringLiteral("queued_count"), snapshot.queuedCount);
    json.insert(QStringLiteral("running_count"), snapshot.runningCount);
    json.insert(QStringLiteral("retry_wait_count"), snapshot.retryWaitCount);
    json.insert(QStringLiteral("partial_count"), snapshot.partialCount);
    json.insert(QStringLiteral("done_count"), snapshot.doneCount);
    json.insert(QStringLiteral("failed_count"), snapshot.failedCount);
    json.insert(QStringLiteral("skipped_count"), snapshot.skippedCount);
    json.insert(QStringLiteral("tombstone_count"), snapshot.tombstoneCount);
    json.insert(QStringLiteral("estimated"), snapshot.estimated);
    json.insert(QStringLiteral("overall_percent"), snapshot.overallPercent);
    json.insert(QStringLiteral("phase_percent"), snapshot.phasePercent);
    json.insert(QStringLiteral("eta_text"), snapshot.etaText);
    json.insert(QStringLiteral("speed_text"), snapshot.speedText);
    json.insert(QStringLiteral("checkpoint_at"), toIsoString(snapshot.checkpointAt));
    json.insert(QStringLiteral("auto_saved_at"), toIsoString(snapshot.autoSavedAt));

    return writeJsonFile(progressSnapshotPath(), json);
}

bool StorageManager::loadProgressSnapshot(ProgressSnapshot *snapshot) const
{
    if (snapshot == nullptr) {
        return false;
    }

    QJsonObject json;
    if (!loadJsonObject(progressSnapshotPath(), &json)) {
        return false;
    }
    ProgressSnapshot restored;
    restored.phaseName = json.value(QStringLiteral("phase_name")).toString(restored.phaseName);
    restored.currentUrl = json.value(QStringLiteral("current_url")).toString();
    restored.currentEntity = json.value(QStringLiteral("current_entity")).toString();
    restored.discoveredCount = json.value(QStringLiteral("discovered_count")).toInt();
    restored.queuedCount = json.value(QStringLiteral("queued_count")).toInt();
    restored.runningCount = json.value(QStringLiteral("running_count")).toInt();
    restored.retryWaitCount = json.value(QStringLiteral("retry_wait_count")).toInt();
    restored.partialCount = json.value(QStringLiteral("partial_count")).toInt();
    restored.doneCount = json.value(QStringLiteral("done_count")).toInt();
    restored.failedCount = json.value(QStringLiteral("failed_count")).toInt();
    restored.skippedCount = json.value(QStringLiteral("skipped_count")).toInt();
    restored.tombstoneCount = json.value(QStringLiteral("tombstone_count")).toInt();
    restored.estimated = json.value(QStringLiteral("estimated")).toBool(true);
    restored.overallPercent = json.value(QStringLiteral("overall_percent")).toInt();
    restored.phasePercent = json.value(QStringLiteral("phase_percent")).toInt();
    restored.etaText = json.value(QStringLiteral("eta_text")).toString(restored.etaText);
    restored.speedText = json.value(QStringLiteral("speed_text")).toString(restored.speedText);
    restored.checkpointAt = fromIsoString(json.value(QStringLiteral("checkpoint_at")));
    restored.autoSavedAt = fromIsoString(json.value(QStringLiteral("auto_saved_at")));

    *snapshot = restored;
    return true;
}

bool StorageManager::saveResumeState(const ResumeState &state) const
{
    if (m_readOnly) {
        return false;
    }
    ensureBackupDirectories();

    QJsonObject json;
    json.insert(QStringLiteral("last_checkpoint_at"), toIsoString(state.lastCheckpointAt));
    json.insert(QStringLiteral("last_resume_at"), toIsoString(state.lastResumeAt));
    json.insert(QStringLiteral("last_stop_reason"), state.lastStopReason);
    json.insert(QStringLiteral("resume_summary"), state.resumeSummary);

    return writeJsonFile(resumeStatePath(), json);
}

bool StorageManager::loadResumeState(ResumeState *state) const
{
    if (state == nullptr) {
        return false;
    }

    QJsonObject json;
    if (!loadJsonObject(resumeStatePath(), &json)) {
        return false;
    }
    ResumeState restored;
    restored.lastCheckpointAt = fromIsoString(json.value(QStringLiteral("last_checkpoint_at")));
    restored.lastResumeAt = fromIsoString(json.value(QStringLiteral("last_resume_at")));
    restored.lastStopReason = json.value(QStringLiteral("last_stop_reason")).toString(restored.lastStopReason);
    restored.resumeSummary = json.value(QStringLiteral("resume_summary")).toString(restored.resumeSummary);

    *state = restored;
    return true;
}

bool StorageManager::resetBackupData()
{
    if (m_readOnly) {
        return false;
    }

    const QString rootPath = QFileInfo(m_backupRoot).absoluteFilePath();
    if (rootPath.isEmpty() || rootPath == QStringLiteral("/") || rootPath.size() < 5) {
        return false;
    }

    resetDatabaseConnection();

    QDir rootDir(rootPath);
    if (rootDir.exists() && !rootDir.removeRecursively()) {
        return false;
    }

    if (!QDir().mkpath(rootPath)) {
        return false;
    }

    m_storageIssue.clear();
    m_readOnly = false;

    if (!ensureBackupDirectories()) {
        return false;
    }
    if (!initializeDatabase()) {
        return false;
    }

    emit pathsChanged();
    notifyBrowseAndStorageChanged();
    return true;
}

bool StorageManager::saveCrawlState(const QString &key, const QString &value) const
{
    if (m_readOnly || key.trimmed().isEmpty()) {
        return false;
    }
    if (!ensureDatabaseOpen()) {
        return false;
    }

    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare(QStringLiteral(
        "INSERT INTO crawl_state (state_key, state_value, updated_at) "
        "VALUES (:state_key, :state_value, :updated_at) "
        "ON CONFLICT(state_key) DO UPDATE SET "
        "state_value=excluded.state_value, updated_at=excluded.updated_at"));
    query.bindValue(QStringLiteral(":state_key"), key);
    query.bindValue(QStringLiteral(":state_value"), value);
    query.bindValue(QStringLiteral(":updated_at"), QDateTime::currentDateTime().toString(Qt::ISODateWithMs));
    const bool ok = query.exec();
    if (ok) {
        notifyStorageChanged();
    }
    return ok;
}

QString StorageManager::loadCrawlState(const QString &key) const
{
    if (key.trimmed().isEmpty() || !ensureDatabaseOpen()) {
        return QString();
    }

    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT state_value FROM crawl_state WHERE state_key=:state_key"));
    query.bindValue(QStringLiteral(":state_key"), key);
    if (!query.exec() || !query.next()) {
        return QString();
    }
    return query.value(0).toString();
}

bool StorageManager::clearCrawlState(const QString &key) const
{
    if (m_readOnly || key.trimmed().isEmpty()) {
        return false;
    }
    if (!ensureDatabaseOpen()) {
        return false;
    }

    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare(QStringLiteral("DELETE FROM crawl_state WHERE state_key=:state_key"));
    query.bindValue(QStringLiteral(":state_key"), key);
    const bool ok = query.exec();
    if (ok) {
        notifyStorageChanged();
    }
    return ok;
}

bool StorageManager::cleanupLegacyOwnCommentSeedData()
{
    if (m_readOnly || !ensureDatabaseOpen()) {
        return false;
    }

    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    if (!db.transaction()) {
        return false;
    }

    QSqlQuery query(db);
    const bool seedOk = query.exec(QStringLiteral(
        "DELETE FROM seed_items "
        "WHERE entity_type='comment' AND page_type='comments'"));
    const bool jobOk = query.exec(QStringLiteral(
        "DELETE FROM job_queue "
        "WHERE job_type='comment' AND entity_key LIKE 'comment:%'"));

    if (!seedOk || !jobOk) {
        db.rollback();
        return false;
    }

    const bool committed = db.commit();
    if (committed) {
        writeManifest();
        notifyBrowseAndStorageChanged();
    }
    return committed;
}

bool StorageManager::appendLogEvent(const QString &source, const QString &level, const QString &message) const
{
    if (m_readOnly) {
        return false;
    }
    ensureBackupDirectories();

    QJsonObject event;
    event.insert(QStringLiteral("at"), QDateTime::currentDateTime().toString(Qt::ISODateWithMs));
    event.insert(QStringLiteral("source"), source);
    event.insert(QStringLiteral("level"), level);
    event.insert(QStringLiteral("message"), message);

    const QString path = (level == QStringLiteral("error")) ? errorLogPath() : requestLogPath();
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append)) {
        return false;
    }
    file.write(QJsonDocument(event).toJson(QJsonDocument::Compact));
    file.write("\n");
    const bool ok = file.flush();
    if (ok) {
        writeManifest();
        notifyStorageChanged();
    }
    return ok;
}

bool StorageManager::clearRequestLog() const
{
    return clearLogFile(requestLogPath());
}

bool StorageManager::clearErrorLog() const
{
    return clearLogFile(errorLogPath());
}

bool StorageManager::archiveFixture(const QString &source,
                                    const QString &url,
                                    ResponseClass responseClass,
                                    const QString &body,
                                    const QString &expectedParserVersion,
                                    const QString &note) const
{
    if (m_readOnly || body.isEmpty()) {
        return false;
    }

    ensureBackupDirectories();
    const QString datePart = QDate::currentDate().toString(QStringLiteral("yyyy_MM_dd"));
    const QString sanitizedBody = sanitizeFixtureBody(body);
    const QByteArray bodyBytes = sanitizedBody.toUtf8();
    const QString bodyHash = QString::fromLatin1(
        QCryptographicHash::hash(bodyBytes, QCryptographicHash::Sha1).toHex().left(10));
    const QString responseClassText = toString(responseClass);
    const QString fixtureDir = QStringLiteral("%1/%2/%3/%4/%5_%6")
                                   .arg(fixturesRootPath(),
                                        datePart,
                                        source,
                                        responseClassText,
                                        QDateTime::currentDateTime().toString(QStringLiteral("hhmmsszzz")),
                                        bodyHash);

    if (!QDir().mkpath(fixtureDir)) {
        return false;
    }

    QJsonObject meta;
    meta.insert(QStringLiteral("source"), source);
    meta.insert(QStringLiteral("source_url"), url);
    meta.insert(QStringLiteral("fetched_at"), QDateTime::currentDateTime().toString(Qt::ISODateWithMs));
    meta.insert(QStringLiteral("response_class"), responseClassText);
    meta.insert(QStringLiteral("expected_parser_version"), expectedParserVersion);
    meta.insert(QStringLiteral("note"), note);
    meta.insert(QStringLiteral("body_size"), bodyBytes.size());
    meta.insert(QStringLiteral("sanitized"), true);

    QSaveFile metaFile(fixtureDir + QStringLiteral("/meta.json"));
    if (!metaFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    metaFile.write(QJsonDocument(meta).toJson(QJsonDocument::Indented));
    if (!metaFile.commit()) {
        return false;
    }

    const QString bodyFileName = sanitizedBody.contains(QLatin1Char('<'))
        ? QStringLiteral("/body.html")
        : QStringLiteral("/body.txt");
    QSaveFile bodyFile(fixtureDir + bodyFileName);
    if (!bodyFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    bodyFile.write(bodyBytes);
    return bodyFile.commit();
}

int StorageManager::pendingJobCount(const QString &jobType) const
{
    if (!ensureDatabaseOpen()) {
        return 0;
    }

    const JobRepository repository = jobRepository();
    return repository.pendingJobCount(jobType);
}

QList<JobStatusCountRecord> StorageManager::jobStatusCounts() const
{
    if (!ensureDatabaseOpen()) {
        return {};
    }

    const JobRepository repository = jobRepository();
    return repository.jobStatusCounts();
}

QList<JobQueueRecord> StorageManager::recentJobs(int limit, bool pendingOnly) const
{
    if (!ensureDatabaseOpen()) {
        return {};
    }

    const JobRepository repository = jobRepository();
    return repository.recentJobs(limit, pendingOnly);
}

FailedRetryResult StorageManager::retryFailedJobs(bool includeUnknownReason)
{
    FailedRetryResult result;
    if (m_readOnly || !ensureDatabaseOpen()) {
        return result;
    }

    const JobRepository repository = jobRepository();
    const QList<JobQueueRecord> failedJobs = repository.failedJobsForBoard();
    result.foundFailedCount = failedJobs.size();
    if (failedJobs.isEmpty()) {
        return result;
    }

    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    if (!db.transaction()) {
        return result;
    }

    const QDateTime queuedAt = QDateTime::currentDateTime();
    const QString queuedAtIso = queuedAt.toString(Qt::ISODateWithMs);

    bool ok = true;
    for (const JobQueueRecord &job : failedJobs) {
        bool allow = false;
        QString skipReason;
        const QString reasonCode = FailureReasonPolicy::extractReasonCodeFromPayload(job.payloadJson);

        if (job.jobType == QStringLiteral("article")) {
            allow = true;
        } else if (job.jobType == QStringLiteral("comment")) {
            if (FailureReasonPolicy::isCommentManualRetryAllowed(reasonCode, includeUnknownReason)) {
                allow = true;
            } else if (reasonCode.isEmpty()) {
                skipReason = QStringLiteral("unknown_reason");
            } else {
                skipReason = QStringLiteral("not_retryable:%1").arg(reasonCode);
            }
        } else {
            skipReason = QStringLiteral("unsupported_job_type:%1").arg(job.jobType);
        }

        if (!allow) {
            FailedRetrySkippedItem skipped;
            skipped.jobType = job.jobType;
            skipped.entityKey = job.entityKey;
            skipped.reason = skipReason;
            result.skipped.append(skipped);
            continue;
        }

        const QString mergedPayload = mergedManualRetryPayload(job.payloadJson, queuedAt);
        if (!repository.requeueFailedJob(job.jobType, job.entityKey, mergedPayload, queuedAtIso)) {
            ok = false;
            break;
        }

        if (job.jobType == QStringLiteral("article")) {
            result.requeuedArticleCount += 1;
            result.requeuedArticleKeys.append(job.entityKey);
        } else if (job.jobType == QStringLiteral("comment")) {
            result.requeuedCommentCount += 1;
            result.requeuedCommentKeys.append(job.entityKey);
        }
    }

    result.skippedCount = result.skipped.size();

    if (!ok) {
        db.rollback();
        result.requeuedArticleCount = 0;
        result.requeuedCommentCount = 0;
        result.requeuedArticleKeys.clear();
        result.requeuedCommentKeys.clear();
        return result;
    }

    if (!db.commit()) {
        result.requeuedArticleCount = 0;
        result.requeuedCommentCount = 0;
        result.requeuedArticleKeys.clear();
        result.requeuedCommentKeys.clear();
        return result;
    }

    if (result.requeuedArticleCount > 0 || result.requeuedCommentCount > 0) {
        notifyBrowseAndStorageChanged();
    }
    return result;
}

bool StorageManager::recoverInterruptedJobs(const QString &resumeRunningJobsAs) const
{
    if (m_readOnly) {
        return false;
    }
    if (!ensureDatabaseOpen()) {
        return false;
    }

    const JobRepository repository = jobRepository();
    const bool ok = repository.recoverInterruptedJobs(resumeRunningJobsAs);
    if (ok) {
        notifyStorageChanged();
    }
    return ok;
}

bool StorageManager::setJobStatus(const QString &jobType,
                                  const QString &entityKey,
                                  const QString &status,
                                  const QString &payloadJson) const
{
    if (m_readOnly) {
        return false;
    }
    if (!ensureDatabaseOpen()) {
        return false;
    }

    const JobRepository repository = jobRepository();
    const bool ok = repository.setJobStatus(jobType, entityKey, status, payloadJson);
    if (ok) {
        notifyStorageChanged();
    }
    return ok;
}

bool StorageManager::setSeedStatus(const QString &recordKey, const QString &statusText) const
{
    if (m_readOnly) {
        return false;
    }
    if (!ensureDatabaseOpen()) {
        return false;
    }

    const SeedRepository repository = seedRepository();
    const bool ok = repository.setSeedStatus(recordKey, statusText);
    if (ok) {
        notifyStorageChanged();
    }
    return ok;
}

bool StorageManager::upsertSeedPage(const SeedPageSnapshot &snapshot)
{
    if (m_readOnly) {
        return false;
    }
    if (!ensureDatabaseOpen()) {
        return false;
    }

    const SeedRepository repository = seedRepository();
    const bool committed = repository.upsertSeedPage(snapshot);
    if (committed) {
        writeManifest();
        notifyStorageChanged();
    }
    return committed;
}

QList<BrowseRecord> StorageManager::articleSeedRecords(bool onlyPending) const
{
    if (!ensureDatabaseOpen()) {
        return {};
    }

    const SeedRepository repository = seedRepository();
    return repository.articleSeedRecords(onlyPending);
}

QList<BrowseRecord> StorageManager::articleFailedRetryRecords(const QStringList &recordKeys) const
{
    if (recordKeys.isEmpty()) {
        return {};
    }

    const QList<BrowseRecord> records = articleSeedRecords(false);
    const QSet<QString> keySet(recordKeys.cbegin(), recordKeys.cend());
    QList<BrowseRecord> filtered;
    filtered.reserve(recordKeys.size());
    for (const BrowseRecord &record : records) {
        if (keySet.contains(record.recordKey)) {
            filtered.append(record);
        }
    }
    return filtered;
}

bool StorageManager::saveArticleRevision(const ArticleDetailRecord &detail, int *revisionNo, int preferredRevisionNo)
{
    if (m_readOnly) {
        return false;
    }
    if (!ensureDatabaseOpen() || detail.articleSn.isEmpty()) {
        return false;
    }

    const RevisionRepository repository = revisionRepository();
    const bool committed = repository.saveArticleRevision(detail, revisionNo, preferredRevisionNo);
    if (committed) {
        writeManifest();
        notifyBrowseAndStorageChanged();
    }
    return committed;
}

QList<BrowseRecord> StorageManager::commentSourceArticleRecords(bool onlyPending) const
{
    if (!ensureDatabaseOpen()) {
        return {};
    }

    const SeedRepository repository = seedRepository();
    return repository.commentSourceArticleRecords(onlyPending);
}

QList<BrowseRecord> StorageManager::commentFailedRetryRecords(const QStringList &recordKeys) const
{
    if (recordKeys.isEmpty()) {
        return {};
    }

    const QList<BrowseRecord> records = commentSourceArticleRecords(false);
    const QSet<QString> keySet(recordKeys.cbegin(), recordKeys.cend());
    QList<BrowseRecord> filtered;
    filtered.reserve(recordKeys.size());
    for (const BrowseRecord &record : records) {
        if (keySet.contains(record.recordKey)) {
            filtered.append(record);
        }
    }
    return filtered;
}

int StorageManager::nextCommentRevisionNo(const QString &commentSn) const
{
    if (commentSn.isEmpty() || !ensureDatabaseOpen()) {
        return 1;
    }

    const RevisionRepository repository = revisionRepository();
    return repository.nextCommentRevisionNo(commentSn);
}

bool StorageManager::saveCommentRevision(const CommentDetailRecord &detail, int *revisionNo)
{
    if (m_readOnly) {
        return false;
    }
    if (!ensureDatabaseOpen() || detail.commentSn.isEmpty()) {
        return false;
    }

    const RevisionRepository repository = revisionRepository();
    const bool committed = repository.saveCommentRevision(detail, revisionNo);
    if (committed) {
        writeManifest();
        notifyBrowseAndStorageChanged();
    }
    return committed;
}

QList<BrowseRecord> StorageManager::browseRecords(const QString &typeFilter,
                                                  const QString &searchText,
                                                  const QString &jobStatusFilter,
                                                  const QString &sortOrder) const
{
    if (!ensureDatabaseOpen()) {
        return {};
    }

    const BrowseRepository repository = browseRepository();
    return repository.browseRecords(typeFilter, searchText, jobStatusFilter, sortOrder);
}

BrowseRecord StorageManager::browseRecord(const QString &recordKey, int revisionNo) const
{
    if (!ensureDatabaseOpen()) {
        return {};
    }

    const BrowseRepository repository = browseRepository();
    return repository.browseRecord(recordKey, revisionNo);
}

QList<int> StorageManager::revisionNumbers(const QString &recordKey) const
{
    if (!ensureDatabaseOpen()) {
        return {};
    }

    const BrowseRepository repository = browseRepository();
    return repository.revisionNumbers(recordKey);
}

QList<BrowseRecord> StorageManager::browseThreadCommentsByArticle(const QString &articleSn,
                                                                  const QString &sortOrder) const
{
    if (!ensureDatabaseOpen() || articleSn.isEmpty()) {
        return {};
    }

    const BrowseRepository repository = browseRepository();
    return repository.browseThreadCommentsByArticle(articleSn, sortOrder);
}

BackupVerificationReport StorageManager::verifyLocalBackup(bool applyRepairQueue)
{
    if (!ensureDatabaseOpen() && QFileInfo::exists(dbPath())) {
        BackupVerificationReport report;
        report.verifiedAt = QDateTime::currentDateTime();
        report.boardCd = m_settings.boardCd;
        report.reportSchemaVersion = QStringLiteral("2026.04.14-a");
        report.sourceSnapshotHash = currentVerificationSourceSnapshotHash();
        report.inconsistencyCount += 1;
        report.blockingErrors.append(QStringLiteral("database_open_failed"));
        BackupVerificationIssue issue;
        issue.severity = QStringLiteral("error");
        issue.scope = QStringLiteral("storage");
        issue.entityKey = QStringLiteral("database");
        issue.message = QStringLiteral("백업 DB를 열 수 없습니다.");
        report.issues.append(issue);
        report.errorCount += 1;
        return report;
    }

    const VerificationService service = verificationService();
    const BackupVerificationReport report = service.verifyLocalBackup(applyRepairQueue);
    if (report.appliedToQueue) {
        notifyBrowseAndStorageChanged();
    }
    return report;
}

BrowseRepository StorageManager::browseRepository() const
{
    return BrowseRepository(m_connectionName, m_settings.boardCd);
}

JobRepository StorageManager::jobRepository() const
{
    return JobRepository(m_connectionName, m_settings.boardCd);
}

SeedRepository StorageManager::seedRepository() const
{
    return SeedRepository(m_connectionName, m_settings.boardCd);
}

RevisionRepository StorageManager::revisionRepository() const
{
    return RevisionRepository(m_connectionName, m_backupRoot);
}

VerificationService StorageManager::verificationService() const
{
    return VerificationService(m_connectionName,
                               m_settings.boardCd,
                               dbPath(),
                               manifestPath(),
                               verificationReportPath(),
                               currentVerificationSourceSnapshotHash(),
                               m_readOnly);
}

void StorageManager::notifyStorageChanged() const
{
    emit const_cast<StorageManager *>(this)->storageChanged();
}

void StorageManager::notifyBrowseAndStorageChanged() const
{
    emit const_cast<StorageManager *>(this)->browseDataChanged();
    emit const_cast<StorageManager *>(this)->storageChanged();
}

bool StorageManager::clearLogFile(const QString &path) const
{
    if (m_readOnly) {
        return false;
    }
    ensureBackupDirectories();
    QFile file(path);
    const bool ok = file.open(QIODevice::WriteOnly | QIODevice::Truncate);
    if (ok) {
        file.close();
        notifyStorageChanged();
    }
    return ok;
}

bool StorageManager::writeJsonFile(const QString &path, const QJsonObject &json) const
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }

    file.write(QJsonDocument(json).toJson(QJsonDocument::Indented));
    return file.commit();
}

bool StorageManager::loadJsonObject(const QString &path, QJsonObject *json) const
{
    if (json == nullptr) {
        return false;
    }

    QFile file(path);
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
        return false;
    }

    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    if (!document.isObject()) {
        return false;
    }

    *json = document.object();
    return true;
}

bool StorageManager::ensureDatabaseOpen() const
{
    if (QSqlDatabase::contains(m_connectionName)) {
        QSqlDatabase db = QSqlDatabase::database(m_connectionName);
        if (db.isOpen()) {
            return true;
        }
        db.setConnectOptions(m_readOnly ? QStringLiteral("QSQLITE_OPEN_READONLY") : QString());
        db.setDatabaseName(dbPath());
        return db.open();
    }

    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    db.setConnectOptions(m_readOnly ? QStringLiteral("QSQLITE_OPEN_READONLY") : QString());
    db.setDatabaseName(dbPath());
    return db.open();
}

void StorageManager::resetDatabaseConnection() const
{
    if (!QSqlDatabase::contains(m_connectionName)) {
        return;
    }

    {
        QSqlDatabase db = QSqlDatabase::database(m_connectionName);
        if (db.isOpen()) {
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(m_connectionName);
}

QString StorageManager::sanitizeFixtureBody(const QString &body) const
{
    QString sanitized = body;
    sanitized.replace(QRegularExpression(QStringLiteral(R"rx(\b\d{1,3}(?:\.\d{1,3}){3}\b)rx")),
                      QStringLiteral("0.0.0.0"));
    sanitized.replace(QRegularExpression(QStringLiteral(R"rx([A-Z0-9._%+-]+@[A-Z0-9.-]+\.[A-Z]{2,})rx"),
                                         QRegularExpression::CaseInsensitiveOption),
                      QStringLiteral("user@example.invalid"));
    sanitized.replace(QRegularExpression(QStringLiteral(R"rx(data-author-id\s*=\s*["'][^"']*["'])rx"),
                                         QRegularExpression::CaseInsensitiveOption),
                      QStringLiteral("data-author-id=\"masked-author\""));
    sanitized.replace(QRegularExpression(QStringLiteral(R"rx((?:id|name)\s*=\s*["'](?:writer|userId)["'][^>]*value\s*=\s*["'][^"']*["'])rx"),
                                         QRegularExpression::CaseInsensitiveOption),
                      QStringLiteral("value=\"masked-user\""));
    return sanitized;
}

QString StorageManager::currentVerificationSourceSnapshotHash() const
{
    QString manifestUpdatedAt;
    if (QFileInfo::exists(manifestPath())) {
        QFile manifestFile(manifestPath());
        if (manifestFile.open(QIODevice::ReadOnly)) {
            const QJsonDocument manifestDoc = QJsonDocument::fromJson(manifestFile.readAll());
            if (manifestDoc.isObject()) {
                manifestUpdatedAt = manifestDoc.object().value(QStringLiteral("last_updated_at")).toString();
            }
        }
    }

    QString latestJobUpdatedAt;
    QString latestArticleFetchedAt;
    QString latestCommentFetchedAt;
    if (ensureDatabaseOpen()) {
        QSqlDatabase db = QSqlDatabase::database(m_connectionName);
        QSqlQuery query(db);
        if (query.exec(QStringLiteral("SELECT COALESCE(MAX(updated_at), '') FROM job_queue")) && query.next()) {
            latestJobUpdatedAt = query.value(0).toString();
        }
        if (query.exec(QStringLiteral("SELECT COALESCE(MAX(fetched_at), '') FROM article_revisions")) && query.next()) {
            latestArticleFetchedAt = query.value(0).toString();
        }
        if (query.exec(QStringLiteral("SELECT COALESCE(MAX(fetched_at), '') FROM comment_revisions")) && query.next()) {
            latestCommentFetchedAt = query.value(0).toString();
        }
    }

    const QString seedState = QStringLiteral("%1|%2|%3|%4|%5|%6")
                                  .arg(m_settings.boardCd,
                                       manifestUpdatedAt,
                                       latestJobUpdatedAt,
                                       latestArticleFetchedAt,
                                       latestCommentFetchedAt,
                                       QFileInfo(dbPath()).exists()
                                           ? QString::number(QFileInfo(dbPath()).size())
                                           : QStringLiteral("0"));
    return QString::fromLatin1(
        QCryptographicHash::hash(seedState.toUtf8(), QCryptographicHash::Sha1).toHex());
}

bool StorageManager::writeManifest() const
{
    if (m_readOnly) {
        return false;
    }
    ensureBackupDirectories();
    const QString nowIso = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);

    int schemaVersion = 0;
    if (ensureDatabaseOpen()) {
        QSqlDatabase db = QSqlDatabase::database(m_connectionName);
        QSqlQuery query(db);
        if (query.exec(QStringLiteral("PRAGMA user_version")) && query.next()) {
            schemaVersion = query.value(0).toInt();
        }
    }

    QJsonObject settingsJson;
    settingsJson.insert(QStringLiteral("board_cd"), m_settings.boardCd);
    settingsJson.insert(QStringLiteral("backup_root"), m_backupRoot);
    settingsJson.insert(QStringLiteral("authenticated_fetch_mode"), m_settings.authenticatedFetchMode);
    settingsJson.insert(QStringLiteral("save_raw_html"), m_settings.saveRawHtml);
    settingsJson.insert(QStringLiteral("save_sensitive_meta"), m_settings.saveSensitiveMeta);
    settingsJson.insert(QStringLiteral("preserve_revisions"), m_settings.preserveRevisions);
    settingsJson.insert(QStringLiteral("include_thread_comments"), m_settings.includeThreadComments);
    settingsJson.insert(QStringLiteral("profile_storage_mode"), QStringLiteral("webengine_profile"));
    settingsJson.insert(QStringLiteral("sensitive_export_mode"), m_settings.saveSensitiveMeta
                            ? QStringLiteral("enabled")
                            : QStringLiteral("disabled"));

    QJsonObject manifest;
    manifest.insert(QStringLiteral("backup_root_version"), QString::fromLatin1(kCurrentBackupRootVersion));
    manifest.insert(QStringLiteral("schema_version"), schemaVersion);
    manifest.insert(QStringLiteral("schema_migrated_at"), nowIso);
    manifest.insert(QStringLiteral("created_at"), nowIso);
    manifest.insert(QStringLiteral("last_updated_at"), nowIso);
    manifest.insert(QStringLiteral("app_version"), QCoreApplication::applicationVersion());
    manifest.insert(QStringLiteral("default_article_parser_version"), ArticleDetailParser::version());
    manifest.insert(QStringLiteral("default_comment_parser_version"), CommentFragmentParser::version());
    manifest.insert(QStringLiteral("root_absolute_path"), QFileInfo(m_backupRoot).absoluteFilePath());
    manifest.insert(QStringLiteral("settings"), settingsJson);

    if (QFileInfo::exists(manifestPath())) {
        QFile currentFile(manifestPath());
        if (currentFile.open(QIODevice::ReadOnly)) {
            const QJsonDocument existingDoc = QJsonDocument::fromJson(currentFile.readAll());
            if (existingDoc.isObject()) {
                const QString createdAt = existingDoc.object().value(QStringLiteral("created_at")).toString();
                if (!createdAt.isEmpty()) {
                    manifest.insert(QStringLiteral("created_at"), createdAt);
                }
            }
        }
    }

    QSaveFile file(manifestPath());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    file.write(QJsonDocument(manifest).toJson(QJsonDocument::Indented));
    return file.commit();
}

QString StorageManager::articleRevisionDir(const QString &articleSn, int revisionNo) const
{
    return m_backupRoot + QStringLiteral("/articles/%1/rev_%2")
                              .arg(articleSn)
                              .arg(revisionNo, 4, 10, QChar('0'));
}

QString StorageManager::articleJsonPath(const QString &articleSn, int revisionNo) const
{
    return articleRevisionDir(articleSn, revisionNo) + QStringLiteral("/article.json");
}

QString StorageManager::articleHtmlPath(const QString &articleSn, int revisionNo) const
{
    return articleRevisionDir(articleSn, revisionNo) + QStringLiteral("/article_local.html");
}

QString StorageManager::commentRevisionDir(const QString &commentSn, int revisionNo) const
{
    return m_backupRoot + QStringLiteral("/comments/%1/rev_%2")
                              .arg(commentSn)
                              .arg(revisionNo, 4, 10, QChar('0'));
}

QString StorageManager::commentJsonPath(const QString &commentSn, int revisionNo) const
{
    return commentRevisionDir(commentSn, revisionNo) + QStringLiteral("/comment.json");
}

QString StorageManager::commentHtmlPath(const QString &commentSn, int revisionNo) const
{
    return commentRevisionDir(commentSn, revisionNo) + QStringLiteral("/comment_local.html");
}
