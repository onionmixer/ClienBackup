#pragma once

#include "core/BackupTypes.h"

#include <QString>

class JobRepository
{
public:
    JobRepository(const QString &connectionName, const QString &boardCd);

    int pendingJobCount(const QString &jobType) const;
    QList<JobStatusCountRecord> jobStatusCounts() const;
    QList<JobQueueRecord> recentJobs(int limit, bool pendingOnly) const;
    QList<JobQueueRecord> failedJobsForBoard() const;
    bool requeueFailedJob(const QString &jobType,
                          const QString &entityKey,
                          const QString &payloadJson,
                          const QString &updatedAt) const;
    bool recoverInterruptedJobs(const QString &resumeRunningJobsAs) const;
    bool setJobStatus(const QString &jobType,
                      const QString &entityKey,
                      const QString &status,
                      const QString &payloadJson) const;

private:
    QString m_connectionName;
    QString m_boardCd;
};
