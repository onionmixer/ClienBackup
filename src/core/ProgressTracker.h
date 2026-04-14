#pragma once

#include "core/BackupTypes.h"

#include <QObject>

class ProgressTracker : public QObject
{
    Q_OBJECT

public:
    explicit ProgressTracker(QObject *parent = nullptr);

    ProgressSnapshot snapshot() const;

public slots:
    void restoreSnapshot(const ProgressSnapshot &snapshot);
    void setPhaseName(const QString &phaseName, bool estimated);
    void setCurrentTarget(const QString &entity, const QString &url);
    void setPercentages(int overallPercent, int phasePercent);
    void setCounts(int discovered,
                   int queued,
                   int running,
                   int retryWait,
                   int partial,
                   int done,
                   int failed,
                   int skipped,
                   int tombstone);
    void setEtaText(const QString &etaText);
    void setSpeedText(const QString &speedText);
    void markCheckpoint();
    void markAutoSaved();

signals:
    void snapshotChanged(const ProgressSnapshot &snapshot);

private:
    void publish();

    ProgressSnapshot m_snapshot;
};
