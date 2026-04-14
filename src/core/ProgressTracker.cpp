#include "core/ProgressTracker.h"

ProgressTracker::ProgressTracker(QObject *parent)
    : QObject(parent)
{
}

ProgressSnapshot ProgressTracker::snapshot() const
{
    return m_snapshot;
}

void ProgressTracker::restoreSnapshot(const ProgressSnapshot &snapshot)
{
    m_snapshot = snapshot;
    publish();
}

void ProgressTracker::setPhaseName(const QString &phaseName, bool estimated)
{
    m_snapshot.phaseName = phaseName;
    m_snapshot.estimated = estimated;
    publish();
}

void ProgressTracker::setCurrentTarget(const QString &entity, const QString &url)
{
    m_snapshot.currentEntity = entity;
    m_snapshot.currentUrl = url;
    publish();
}

void ProgressTracker::setPercentages(int overallPercent, int phasePercent)
{
    m_snapshot.overallPercent = overallPercent;
    m_snapshot.phasePercent = phasePercent;
    publish();
}

void ProgressTracker::setCounts(int discovered,
                                int queued,
                                int running,
                                int retryWait,
                                int partial,
                                int done,
                                int failed,
                                int skipped,
                                int tombstone)
{
    m_snapshot.discoveredCount = discovered;
    m_snapshot.queuedCount = queued;
    m_snapshot.runningCount = running;
    m_snapshot.retryWaitCount = retryWait;
    m_snapshot.partialCount = partial;
    m_snapshot.doneCount = done;
    m_snapshot.failedCount = failed;
    m_snapshot.skippedCount = skipped;
    m_snapshot.tombstoneCount = tombstone;
    publish();
}

void ProgressTracker::setEtaText(const QString &etaText)
{
    m_snapshot.etaText = etaText;
    publish();
}

void ProgressTracker::setSpeedText(const QString &speedText)
{
    m_snapshot.speedText = speedText;
    publish();
}

void ProgressTracker::markCheckpoint()
{
    m_snapshot.checkpointAt = QDateTime::currentDateTime();
    publish();
}

void ProgressTracker::markAutoSaved()
{
    m_snapshot.autoSavedAt = QDateTime::currentDateTime();
    publish();
}

void ProgressTracker::publish()
{
    emit snapshotChanged(m_snapshot);
}
