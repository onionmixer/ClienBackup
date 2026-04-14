#include "core/ResumeManager.h"

ResumeManager::ResumeManager(QObject *parent)
    : QObject(parent)
{
}

ResumeState ResumeManager::state() const
{
    return m_state;
}

void ResumeManager::restoreState(const ResumeState &state)
{
    m_state = state;
    publish();
}

void ResumeManager::markCheckpoint()
{
    m_state.lastCheckpointAt = QDateTime::currentDateTime();
    publish();
}

void ResumeManager::markResume(const QString &summary)
{
    m_state.lastResumeAt = QDateTime::currentDateTime();
    m_state.resumeSummary = summary;
    publish();
}

void ResumeManager::markStopped(const QString &reason, const QString &summary)
{
    m_state.lastStopReason = reason;
    m_state.resumeSummary = summary;
    publish();
}

void ResumeManager::publish()
{
    emit stateChanged(m_state);
}
