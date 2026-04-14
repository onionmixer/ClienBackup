#pragma once

#include "core/BackupTypes.h"

#include <QWidget>

class QLabel;
class QProgressBar;
class QPushButton;
class ProgressTracker;
class ResumeManager;
class StorageManager;

class BackupExecutionWidget : public QWidget
{
    Q_OBJECT

public:
    explicit BackupExecutionWidget(ProgressTracker *progressTracker,
                                   ResumeManager *resumeManager,
                                   StorageManager *storageManager,
                                   QWidget *parent = nullptr);

signals:
    void probeRequested();
    void analyzeRequested();
    void fullBackupRequested();
    void incrementalBackupRequested();
    void resumeRequested();
    void retryFailedRequested();
    void dryRunRequested();
    void stopRequested();
    void verifyBackupRequested();
    void resetLocalDataRequested();

private slots:
    void updateFromSnapshot();
    void updateFromResumeState();
    void reloadJobSummary();
    void reloadStorageMode();

public slots:
    void setOperationRunning(bool running);
    void setStopRequested(bool requested);

private:
    void refreshButtonState();

    ProgressTracker *m_progressTracker;
    ResumeManager *m_resumeManager;
    StorageManager *m_storageManager;

    QPushButton *m_probeButton;
    QPushButton *m_analyzeButton;
    QPushButton *m_fullBackupButton;
    QPushButton *m_incrementalBackupButton;
    QPushButton *m_resumeButton;
    QPushButton *m_retryFailedButton;
    QPushButton *m_dryRunButton;
    QPushButton *m_stopButton;
    QPushButton *m_verifyBackupButton;
    QPushButton *m_resetLocalDataButton;

    QProgressBar *m_overallProgress;
    QProgressBar *m_phaseProgress;

    QLabel *m_phaseLabel;
    QLabel *m_currentTargetLabel;
    QLabel *m_countsLabel;
    QLabel *m_etaLabel;
    QLabel *m_speedLabel;
    QLabel *m_checkpointLabel;
    QLabel *m_resumeLabel;
    QLabel *m_queueSummaryLabel;
    QLabel *m_articleQueueSummaryLabel;
    QLabel *m_commentQueueSummaryLabel;
    QLabel *m_recentJobsLabel;
    QLabel *m_storageModeLabel;
    QLabel *m_backupRootLabel;
    QLabel *m_verificationLabel;
    QLabel *m_actionHintLabel;
    QLabel *m_actionDetailLabel;
    bool m_readOnly = false;
    bool m_operationRunning = false;
    bool m_stopRequested = false;
};
