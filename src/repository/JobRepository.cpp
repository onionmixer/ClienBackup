#include "repository/JobRepository.h"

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

JobRepository::JobRepository(const QString &connectionName, const QString &boardCd)
    : m_connectionName(connectionName)
    , m_boardCd(boardCd)
{
}

int JobRepository::pendingJobCount(const QString &jobType) const
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    QString sql = QStringLiteral(
        "SELECT COUNT(*) "
        "FROM job_queue jq "
        "JOIN seed_items s ON s.record_key=jq.entity_key "
        "WHERE jq.job_type=:job_type AND s.board_cd=:board_cd "
        "AND jq.status IN ('queued','running','retry_wait')");
    if (jobType == QStringLiteral("comment")) {
        sql += QStringLiteral(" AND jq.entity_key LIKE 'article:%'");
    }
    query.prepare(sql);
    query.bindValue(QStringLiteral(":job_type"), jobType);
    query.bindValue(QStringLiteral(":board_cd"), m_boardCd);
    if (!query.exec() || !query.next()) {
        return 0;
    }
    return query.value(0).toInt();
}

QList<JobStatusCountRecord> JobRepository::jobStatusCounts() const
{
    QList<JobStatusCountRecord> records;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare(QStringLiteral(
        "SELECT jq.job_type, jq.status, COUNT(*) "
        "FROM job_queue jq "
        "JOIN seed_items s ON s.record_key=jq.entity_key "
        "WHERE s.board_cd=:board_cd "
        "AND (jq.job_type <> 'comment' OR jq.entity_key LIKE 'article:%') "
        "GROUP BY jq.job_type, jq.status "
        "ORDER BY jq.job_type ASC, jq.status ASC"));
    query.bindValue(QStringLiteral(":board_cd"), m_boardCd);
    if (!query.exec()) {
        return records;
    }

    while (query.next()) {
        JobStatusCountRecord record;
        record.jobType = query.value(0).toString();
        record.status = query.value(1).toString();
        record.count = query.value(2).toInt();
        records.append(record);
    }

    return records;
}

QList<JobQueueRecord> JobRepository::recentJobs(int limit, bool pendingOnly) const
{
    QList<JobQueueRecord> records;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QString sql = QStringLiteral(
        "SELECT jq.job_id, jq.job_type, jq.status, jq.entity_key, jq.payload_json, jq.created_at, jq.updated_at "
        "FROM job_queue jq "
        "JOIN seed_items s ON s.record_key=jq.entity_key "
        "WHERE s.board_cd=:board_cd "
        "AND (jq.job_type <> 'comment' OR jq.entity_key LIKE 'article:%')");
    if (pendingOnly) {
        sql += QStringLiteral(" AND jq.status IN ('queued','running','retry_wait')");
    }
    sql += QStringLiteral(" ORDER BY datetime(jq.updated_at) DESC, jq.job_id DESC");
    if (limit > 0) {
        sql += QStringLiteral(" LIMIT %1").arg(limit);
    }

    QSqlQuery query(db);
    query.prepare(sql);
    query.bindValue(QStringLiteral(":board_cd"), m_boardCd);
    if (!query.exec()) {
        return records;
    }

    while (query.next()) {
        JobQueueRecord record;
        record.jobId = query.value(0).toInt();
        record.jobType = query.value(1).toString();
        record.status = query.value(2).toString();
        record.entityKey = query.value(3).toString();
        record.payloadJson = query.value(4).toString();
        record.createdAt = fromSqlDate(query.value(5));
        record.updatedAt = fromSqlDate(query.value(6));
        records.append(record);
    }

    return records;
}

QList<JobQueueRecord> JobRepository::failedJobsForBoard() const
{
    QList<JobQueueRecord> records;
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare(QStringLiteral(
        "SELECT jq.job_id, jq.job_type, jq.status, jq.entity_key, jq.payload_json, jq.created_at, jq.updated_at "
        "FROM job_queue jq "
        "JOIN seed_items s ON s.record_key=jq.entity_key "
        "WHERE s.board_cd=:board_cd "
        "AND jq.status='failed' "
        "AND (jq.job_type <> 'comment' OR jq.entity_key LIKE 'article:%') "
        "ORDER BY datetime(jq.updated_at) DESC, jq.job_id DESC"));
    query.bindValue(QStringLiteral(":board_cd"), m_boardCd);
    if (!query.exec()) {
        return records;
    }

    while (query.next()) {
        JobQueueRecord record;
        record.jobId = query.value(0).toInt();
        record.jobType = query.value(1).toString();
        record.status = query.value(2).toString();
        record.entityKey = query.value(3).toString();
        record.payloadJson = query.value(4).toString();
        record.createdAt = fromSqlDate(query.value(5));
        record.updatedAt = fromSqlDate(query.value(6));
        records.append(record);
    }

    return records;
}

bool JobRepository::requeueFailedJob(const QString &jobType,
                                     const QString &entityKey,
                                     const QString &payloadJson,
                                     const QString &updatedAt) const
{
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare(QStringLiteral(
        "UPDATE job_queue SET "
        "status='queued', "
        "payload_json=CASE WHEN :payload_json IS NULL OR :payload_json='' THEN payload_json ELSE :payload_json END, "
        "updated_at=:updated_at "
        "WHERE job_type=:job_type AND entity_key=:entity_key AND status='failed'"));
    query.bindValue(QStringLiteral(":job_type"), jobType);
    query.bindValue(QStringLiteral(":entity_key"), entityKey);
    if (payloadJson.trimmed().isEmpty()) {
        query.bindValue(QStringLiteral(":payload_json"), QVariant(QVariant::String));
    } else {
        query.bindValue(QStringLiteral(":payload_json"), payloadJson);
    }
    query.bindValue(QStringLiteral(":updated_at"), updatedAt);
    return query.exec();
}

bool JobRepository::recoverInterruptedJobs(const QString &resumeRunningJobsAs) const
{
    const QString replacement = resumeRunningJobsAs.isEmpty()
        ? QStringLiteral("retry_wait")
        : resumeRunningJobsAs;

    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare(QStringLiteral(
        "UPDATE job_queue SET status=:replacement, updated_at=:updated_at "
        "WHERE status='running'"));
    query.bindValue(QStringLiteral(":replacement"), replacement);
    query.bindValue(QStringLiteral(":updated_at"), QDateTime::currentDateTime().toString(Qt::ISODateWithMs));
    return query.exec();
}

bool JobRepository::setJobStatus(const QString &jobType,
                                 const QString &entityKey,
                                 const QString &status,
                                 const QString &payloadJson) const
{
    const QString now = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
    QSqlDatabase db = QSqlDatabase::database(m_connectionName);
    QSqlQuery query(db);
    query.prepare(QStringLiteral(
        "INSERT INTO job_queue (job_type, status, entity_key, payload_json, created_at, updated_at) "
        "VALUES (:job_type, :status, :entity_key, :payload_json, :created_at, :updated_at) "
        "ON CONFLICT(job_type, entity_key) DO UPDATE SET "
        "status=excluded.status, "
        "payload_json=CASE WHEN excluded.payload_json IS NULL OR excluded.payload_json='' THEN job_queue.payload_json ELSE excluded.payload_json END, "
        "updated_at=excluded.updated_at"));
    query.bindValue(QStringLiteral(":job_type"), jobType);
    query.bindValue(QStringLiteral(":status"), status);
    query.bindValue(QStringLiteral(":entity_key"), entityKey);
    if (payloadJson.trimmed().isEmpty()) {
        query.bindValue(QStringLiteral(":payload_json"), QVariant(QVariant::String));
    } else {
        query.bindValue(QStringLiteral(":payload_json"), payloadJson);
    }
    query.bindValue(QStringLiteral(":created_at"), now);
    query.bindValue(QStringLiteral(":updated_at"), now);
    return query.exec();
}
