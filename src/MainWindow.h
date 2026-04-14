#pragma once

#include <QMainWindow>

#include "service/BackupCoordinator.h"

class QCloseEvent;
class QShowEvent;
class QTabWidget;
class SettingsManager;
class ProgressTracker;
class ResumeManager;
class WebSessionManager;
class StorageManager;
class StderrCapture;
class MyArticleSeedFetcher;
class ArticleBackupWorker;
class CommentBackupWorker;
class SettingsWidget;
class LoginWidget;
class BackupExecutionWidget;
class BackupBrowseWidget;
class LogStatusWidget;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(StderrCapture *stderrCapture, QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;

private slots:
    void handleProbeRequested();
    void handleAnalyzeRequested();
    void handleFullBackupRequested();
    void handleIncrementalBackupRequested();
    void handleResumeRequested();
    void handleRetryFailedRequested();
    void handleDryRunRequested();
    void handleStopRequested();
    void handleVerifyBackupRequested();
    void handleResetLocalDataRequested();
    void refreshStatusBar();

private:
    void maybeAutoResume();
    void persistWindowUiState();
    void startResumeFlow();
    bool confirmLocalDataReset();
    void handleResumeVerificationBlocked(const BackupVerificationReport &report);
    void beginResumeTracking(const QString &summary, const QString &phaseNameHint);
    bool prepareResumeVerification(BackupVerificationReport *verification);
    BackupCoordinator::ResumeTarget resolveResumeTarget(const BackupVerificationReport &verification,
                                                        QString *summary,
                                                        int *pendingComments);
    bool performLocalDataReset();
    void resetRuntimeStateAfterLocalDataReset();
    bool handleReadOnlyBlocked(const QString &stopReason = QStringLiteral("read_only"));
    bool handleVerificationBlockedByActiveOperation();
    void handleSeedBusyStateChanged(bool busy);
    void handleArticleBusyStateChanged(bool busy);
    void handleCommentBusyStateChanged(bool busy);
    void syncProgressCountsFromStorage();
    void recomputeProgressPercentages();
    void startPlaceholderPhase(const QString &phaseName,
                               const QString &resumeSummary,
                               int overallPercent,
                               int phasePercent,
                               bool estimated);
    void bindWorkerSignals();
    void bindSeedFetcherSignals();
    void bindArticleWorkerSignals();
    void bindCommentWorkerSignals();
    bool hasActiveOperation(bool includeTransition = true) const;
    void showBusyWarningDialog(const QString &title, const QString &operationName);
    void updateOperationState();
    bool prepareWritableOperation();
    void applyPhaseSetup(const BackupCoordinator::PhaseSetupResult &result);
    void applyStoredProgressUpdate(const BackupCoordinator::PhaseSetupResult &result);
    void handleStoredEntityProgress(const BackupCoordinator::PhaseSetupResult &result, const QString &logLine);
    void handleStoredEntityProgressByLabels(const QString &entityLabel,
                                            const QString &fetchLabel,
                                            const QString &speedText,
                                            const QString &logLine);
    void appendLogLineBySeverity(const QString &message, bool isError);
    void handleNamedWorkerLog(const QString &source, const QString &message, bool isError);
    void handleSeedPageStored(const SeedPageSnapshot &snapshot);
    void handleSeedPageParsed(SeedPageType type, int pageNo, int itemCount, const QString &parserVersion);
    void handleSeedLogMessage(const QString &message);
    void handleSeedErrorMessage(const QString &message);
    void handleSeedFinished(bool success, const QString &summary);
    void handleSeedStopped(const QString &summary);
    void handleArticleLogMessage(const QString &message);
    void handleArticleErrorMessage(const QString &message);
    void handleArticleStored(const QString &articleSn, int revisionNo, int imageCount);
    void handleArticleFinished(bool success, const QString &summary);
    void handleArticleStopped(const QString &summary);
    void handleCommentLogMessage(const QString &message);
    void handleCommentErrorMessage(const QString &message);
    void handleCommentStored(const QString &commentSn, int revisionNo);
    void handleCommentFinished(bool success, const QString &summary);
    void handleCommentStopped(const QString &summary);
    void appendWorkerLog(const QString &source, const QString &level, const QString &message);
    void applyCompletionResult(const BackupCoordinator::CompletionResult &result);
    void completeOperation(const BackupCoordinator::CompletionResult &result,
                           bool resetUserStop,
                           bool clearCommentFlow,
                           bool clearTransition);
    void finalizeStandardWorkerPhase(bool success, const QString &summary, bool clearCommentFlow, bool clearTransition);
    void handleWorkerStopped(const QString &summary, bool clearCommentFlow, bool clearTransition);
    void finalizeSeedPhaseCompletion(bool success, const QString &summary);
    void handleArticleUserStopAfterFinish(const QString &summary);
    void prepareSeedPhase(const QString &phaseName, const QString &summary);
    void startSeedFetchPhase(const QString &phaseName, const QString &summary, bool probeMode);
    void startSeedResumePhase();
    void startArticleBackupPhase(const QString &phaseName, const QString &summary, bool incrementalMode, bool continueWithComments);
    void startCommentBackupPhase(const QString &phaseName, const QString &summary, bool incrementalMode);
    void startFailedRetryArticlePhase(const QString &summary,
                                      const QStringList &articleRecordKeys,
                                      const QStringList &commentRecordKeys);
    void startFailedRetryCommentPhase(const QString &summary,
                                      const QStringList &commentRecordKeys);
    void transitionToCommentPhase(const QString &summary);
    void startResumeTarget(BackupCoordinator::ResumeTarget target, const QString &summary, int pendingComments);
    void showVerificationResult(const BackupVerificationReport &report);
    void appendVerificationLog(const BackupVerificationReport &report);

    SettingsManager *m_settingsManager;
    ProgressTracker *m_progressTracker;
    ResumeManager *m_resumeManager;
    WebSessionManager *m_webSessionManager;
    StorageManager *m_storageManager;
    StderrCapture *m_stderrCapture;
    MyArticleSeedFetcher *m_seedFetcher;
    ArticleBackupWorker *m_articleBackupWorker;
    CommentBackupWorker *m_commentBackupWorker;
    bool m_runCommentBackupAfterArticle = false;
    bool m_incrementalCommentMode = false;
    bool m_seedBusy = false;
    bool m_articleBusy = false;
    bool m_commentBusy = false;
    bool m_failedRetryMode = false;
    bool m_pipelineTransitioning = false;
    bool m_userStopRequested = false;
    bool m_windowUiRestored = false;
    QStringList m_retryCommentRecordKeys;

    QTabWidget *m_tabWidget;
    SettingsWidget *m_settingsWidget;
    LoginWidget *m_loginWidget;
    BackupExecutionWidget *m_executionWidget;
    BackupBrowseWidget *m_browseWidget;
    LogStatusWidget *m_logStatusWidget;
};
