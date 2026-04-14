#pragma once

#include "core/BackupTypes.h"

#include <QObject>

class ResumeManager : public QObject
{
    Q_OBJECT

public:
    explicit ResumeManager(QObject *parent = nullptr);

    ResumeState state() const;

public slots:
    void restoreState(const ResumeState &state);
    void markCheckpoint();
    void markResume(const QString &summary);
    void markStopped(const QString &reason, const QString &summary);

signals:
    void stateChanged(const ResumeState &state);

private:
    void publish();

    ResumeState m_state;
};
