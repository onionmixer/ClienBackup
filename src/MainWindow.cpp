#include "MainWindow.h"

#include "core/ProgressTracker.h"
#include "core/ResumeManager.h"
#include "core/SettingsManager.h"
#include "core/StorageManager.h"
#include "core/StderrCapture.h"
#include "core/WebSessionManager.h"
#include "service/BackupCoordinator.h"
#include "backup/ArticleBackupWorker.h"
#include "backup/CommentBackupWorker.h"
#include "seed/MyArticleSeedFetcher.h"
#include "ui/BackupBrowseWidget.h"
#include "ui/BackupExecutionWidget.h"
#include "ui/LoginWidget.h"
#include "ui/LogStatusWidget.h"
#include "ui/SettingsWidget.h"

#include <QCloseEvent>
#include <QFileInfo>
#include <QMap>
#include <QMessageBox>
#include <QStatusBar>
#include <QShowEvent>
#include <QTabWidget>
#include <QTimer>
#include <Qt>

namespace {

QMessageBox::Icon verificationDialogIconFromSeverity(BackupCoordinator::VerificationDialogSeverity severity)
{
    switch (severity) {
    case BackupCoordinator::VerificationDialogSeverity::Warning:
        return QMessageBox::Warning;
    case BackupCoordinator::VerificationDialogSeverity::Information:
        return QMessageBox::Information;
    case BackupCoordinator::VerificationDialogSeverity::None:
    default:
        return QMessageBox::NoIcon;
    }
}

bool isBackupCompletionPhase(const QString &phaseName)
{
    return phaseName == QStringLiteral("full_backup")
        || phaseName == QStringLiteral("incremental_backup")
        || phaseName == QStringLiteral("resume_article_backup")
        || phaseName == QStringLiteral("comment_backup")
        || phaseName == QStringLiteral("resume_comment_backup");
}


} // namespace


MainWindow::MainWindow(StderrCapture *stderrCapture, QWidget *parent)
    : QMainWindow(parent)
    , m_settingsManager(new SettingsManager(this))
    , m_progressTracker(new ProgressTracker(this))
    , m_resumeManager(new ResumeManager(this))
    , m_webSessionManager(new WebSessionManager(m_settingsManager->settings(), this))
    , m_storageManager(new StorageManager(this))
    , m_stderrCapture(stderrCapture)
    , m_seedFetcher(new MyArticleSeedFetcher(m_webSessionManager, m_storageManager, this))
    , m_articleBackupWorker(new ArticleBackupWorker(m_storageManager, m_webSessionManager, this))
    , m_commentBackupWorker(new CommentBackupWorker(m_storageManager, m_webSessionManager, this))
    , m_tabWidget(new QTabWidget(this))
    , m_settingsWidget(new SettingsWidget(m_settingsManager, this))
    , m_loginWidget(new LoginWidget(m_settingsManager, m_stderrCapture, m_webSessionManager, this))
    , m_executionWidget(new BackupExecutionWidget(m_progressTracker, m_resumeManager, m_storageManager, this))
    , m_browseWidget(new BackupBrowseWidget(m_storageManager, this))
    , m_logStatusWidget(new LogStatusWidget(m_resumeManager, m_webSessionManager, m_storageManager, this))
{
    setWindowTitle(QStringLiteral("Clien Backup"));

    m_storageManager->applySettings(m_settingsManager->settings());
    m_storageManager->initializeDatabase();
    m_storageManager->recoverInterruptedJobs(m_settingsManager->settings().resumeRunningJobsAs);
    m_webSessionManager->importCookies();
    const bool hasProgressSnapshot = [this]() {
        ProgressSnapshot snapshot;
        if (!m_storageManager->loadProgressSnapshot(&snapshot)) {
            return false;
        }
        m_progressTracker->restoreSnapshot(snapshot);
        return true;
    }();

    const bool hasResumeState = [this]() {
        ResumeState state;
        if (!m_storageManager->loadResumeState(&state)) {
            return false;
        }
        m_resumeManager->restoreState(state);
        return true;
    }();

    m_tabWidget->addTab(m_settingsWidget, QStringLiteral("설정"));
    m_tabWidget->addTab(m_loginWidget, QStringLiteral("로그인"));
    m_tabWidget->addTab(m_executionWidget, QStringLiteral("백업 실행"));
    m_tabWidget->addTab(m_browseWidget, QStringLiteral("백업 탐색"));
    m_tabWidget->addTab(m_logStatusWidget, QStringLiteral("로그/상태"));
    setCentralWidget(m_tabWidget);
    resize(1280, 960);

    statusBar();

    if (!hasProgressSnapshot) {
        m_progressTracker->setPhaseName(QStringLiteral("idle"), true);
        m_progressTracker->setCounts(0, 0, 0, 0, 0, 0, 0, 0, 0);
        m_progressTracker->setCurrentTarget(QStringLiteral("-"), QStringLiteral("-"));
        m_progressTracker->setEtaText(QStringLiteral("-"));
        m_progressTracker->setSpeedText(QStringLiteral("-"));
    }
    if (!hasResumeState) {
        m_resumeManager->markStopped(QStringLiteral("none"), QStringLiteral("이전 작업 없음"));
    }

    connect(m_settingsManager, &SettingsManager::settingsChanged, m_storageManager, &StorageManager::applySettings);
    connect(m_settingsManager, &SettingsManager::settingsChanged, m_webSessionManager, &WebSessionManager::applySettings);
    connect(m_settingsManager, &SettingsManager::settingsChanged, m_seedFetcher, &MyArticleSeedFetcher::applySettings);
    connect(m_settingsManager, &SettingsManager::settingsChanged, m_articleBackupWorker, &ArticleBackupWorker::applySettings);
    connect(m_settingsManager, &SettingsManager::settingsChanged, m_commentBackupWorker, &CommentBackupWorker::applySettings);
    connect(m_settingsManager, &SettingsManager::settingsChanged, this, &MainWindow::refreshStatusBar);
    connect(m_progressTracker, &ProgressTracker::snapshotChanged, this, &MainWindow::refreshStatusBar);
    connect(m_webSessionManager, &WebSessionManager::sessionStateChanged, this, &MainWindow::refreshStatusBar);
    connect(m_storageManager, &StorageManager::storageChanged, this, &MainWindow::refreshStatusBar);
    connect(m_storageManager, &StorageManager::storageChanged, this, &MainWindow::syncProgressCountsFromStorage);
    connect(m_progressTracker, &ProgressTracker::snapshotChanged, m_storageManager, &StorageManager::saveProgressSnapshot);
    connect(m_resumeManager, &ResumeManager::stateChanged, m_storageManager, &StorageManager::saveResumeState);
    connect(m_executionWidget, &BackupExecutionWidget::probeRequested, this, &MainWindow::handleProbeRequested);
    connect(m_executionWidget, &BackupExecutionWidget::analyzeRequested, this, &MainWindow::handleAnalyzeRequested);
    connect(m_executionWidget, &BackupExecutionWidget::fullBackupRequested, this, &MainWindow::handleFullBackupRequested);
    connect(m_executionWidget, &BackupExecutionWidget::incrementalBackupRequested, this, &MainWindow::handleIncrementalBackupRequested);
    connect(m_executionWidget, &BackupExecutionWidget::resumeRequested, this, &MainWindow::handleResumeRequested);
    connect(m_executionWidget, &BackupExecutionWidget::retryFailedRequested, this, &MainWindow::handleRetryFailedRequested);
    connect(m_executionWidget, &BackupExecutionWidget::dryRunRequested, this, &MainWindow::handleDryRunRequested);
    connect(m_executionWidget, &BackupExecutionWidget::stopRequested, this, &MainWindow::handleStopRequested);
    connect(m_executionWidget, &BackupExecutionWidget::verifyBackupRequested, this, &MainWindow::handleVerifyBackupRequested);
    connect(m_executionWidget, &BackupExecutionWidget::resetLocalDataRequested, this, &MainWindow::handleResetLocalDataRequested);
    connect(m_seedFetcher, &MyArticleSeedFetcher::busyStateChanged, this, &MainWindow::handleSeedBusyStateChanged);
    connect(m_articleBackupWorker, &ArticleBackupWorker::busyStateChanged, this, &MainWindow::handleArticleBusyStateChanged);
    connect(m_commentBackupWorker, &CommentBackupWorker::busyStateChanged, this, &MainWindow::handleCommentBusyStateChanged);
    m_seedFetcher->applySettings(m_settingsManager->settings());
    m_articleBackupWorker->applySettings(m_settingsManager->settings());
    m_commentBackupWorker->applySettings(m_settingsManager->settings());
    bindWorkerSignals();

    refreshStatusBar();
    updateOperationState();
}

MainWindow::~MainWindow()
{
    persistWindowUiState();
    if (m_loginWidget != nullptr) {
        m_loginWidget->prepareForShutdown();
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!hasActiveOperation()) {
        persistWindowUiState();
        QMainWindow::closeEvent(event);
        return;
    }

    if (m_userStopRequested) {
        QMessageBox::information(this,
                                 BackupCoordinator::closeWhileStoppingTitle(),
                                 BackupCoordinator::closeWhileStoppingText());
        event->ignore();
        return;
    }

    const QMessageBox::StandardButton choice = QMessageBox::warning(
        this,
        BackupCoordinator::closeWhileRunningTitle(),
        BackupCoordinator::closeWhileRunningText(),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::Yes);

    if (choice == QMessageBox::Yes) {
        handleStopRequested();
    }
    event->ignore();
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);

    if (m_windowUiRestored) {
        return;
    }

    m_windowUiRestored = true;

    QTimer::singleShot(0, this, [this]() {
        if (!m_settingsManager->mainWindowGeometry().isEmpty()) {
            restoreGeometry(m_settingsManager->mainWindowGeometry());
        } else {
            resize(1280, 960);
        }

        if (m_settingsManager->mainWindowMaximized()) {
            setWindowState(windowState() | Qt::WindowMaximized);
        }
    });
}

void MainWindow::persistWindowUiState()
{
    if (m_settingsManager == nullptr) {
        return;
    }

    m_settingsManager->saveMainWindowUiState(saveGeometry(), isMaximized());
}

bool MainWindow::confirmLocalDataReset()
{
    const QMessageBox::StandardButton choice = QMessageBox::warning(
        this,
        QStringLiteral("로컬 백업 초기화"),
        QStringLiteral("현재 백업 루트 아래의 로컬 데이터가 모두 삭제됩니다.\n\n"
                       "삭제 경로:\n%1\n\n"
                       "삭제 대상:\n"
                       "- backup.db\n"
                       "- article/comment revisions\n"
                       "- request/error log\n"
                       "- progress/resume snapshot\n"
                       "- fixtures\n\n"
                       "설정과 WebEngine 프로필/쿠키 export 파일은 삭제하지 않습니다.\n"
                       "계속하시겠습니까?")
            .arg(QFileInfo(m_storageManager->backupRoot()).absoluteFilePath()),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    return choice == QMessageBox::Yes;
}

void MainWindow::handleResumeVerificationBlocked(const BackupVerificationReport &report)
{
    const QString blockingSummary = BackupCoordinator::verificationBlockedSummary(report.blockingErrors);
    m_resumeManager->markStopped(QStringLiteral("verification_blocked"), blockingSummary);
    m_logStatusWidget->appendErrorLogLine(blockingSummary);
    statusBar()->showMessage(blockingSummary);
}

void MainWindow::beginResumeTracking(const QString &summary, const QString &phaseNameHint)
{
    m_progressTracker->setPhaseName(phaseNameHint, true);
    m_progressTracker->setCurrentTarget(QStringLiteral("resume"), QStringLiteral("job_queue"));
    m_progressTracker->markCheckpoint();
    m_progressTracker->markAutoSaved();
    m_resumeManager->markResume(summary);
}

bool MainWindow::prepareResumeVerification(BackupVerificationReport *verification)
{
    if (handleReadOnlyBlocked(QStringLiteral("read_only"))) {
        return false;
    }

    m_storageManager->recoverInterruptedJobs(m_settingsManager->settings().resumeRunningJobsAs);

    *verification = m_storageManager->verifyLocalBackup(true);
    if (!verification->blockingErrors.isEmpty()) {
        handleResumeVerificationBlocked(*verification);
        return false;
    }

    return true;
}

BackupCoordinator::ResumeTarget MainWindow::resolveResumeTarget(const BackupVerificationReport &verification,
                                                                QString *summary,
                                                                int *pendingComments)
{
    const int pendingArticles = m_storageManager->pendingJobCount(QStringLiteral("article"));
    *pendingComments = m_storageManager->pendingJobCount(QStringLiteral("comment"));
    const bool hasIncompleteSeedAnalysis = m_storageManager->hasIncompleteSeedAnalysis();
    *summary = BackupCoordinator::resumeSummary(pendingArticles, *pendingComments);

    const ProgressSnapshot snapshot = m_progressTracker->snapshot();
    return BackupCoordinator::preferredResumeTarget(snapshot.phaseName,
                                                    verification.recommendedResumeTarget,
                                                    hasIncompleteSeedAnalysis,
                                                    pendingArticles,
                                                    *pendingComments);
}

bool MainWindow::performLocalDataReset()
{
    if (!confirmLocalDataReset()) {
        return false;
    }

    if (!m_storageManager->resetBackupData()) {
        QMessageBox::critical(this,
                              QStringLiteral("초기화 실패"),
                              BackupCoordinator::resetFailureText(m_storageManager->storageIssue()));
        return false;
    }

    resetRuntimeStateAfterLocalDataReset();
    m_tabWidget->setCurrentWidget(m_executionWidget);
    statusBar()->showMessage(QStringLiteral("로컬 백업 데이터를 초기화했습니다."));
    return true;
}

void MainWindow::resetRuntimeStateAfterLocalDataReset()
{
    m_progressTracker->setPhaseName(QStringLiteral("idle"), true);
    m_progressTracker->setCurrentTarget(QStringLiteral("-"), QStringLiteral("-"));
    m_progressTracker->setPercentages(0, 0);
    m_progressTracker->setCounts(0, 0, 0, 0, 0, 0, 0, 0, 0);
    m_progressTracker->setEtaText(QStringLiteral("-"));
    m_progressTracker->setSpeedText(QStringLiteral("-"));
    m_progressTracker->markCheckpoint();
    m_progressTracker->markAutoSaved();
    m_resumeManager->markStopped(QStringLiteral("none"), QStringLiteral("로컬 백업 데이터 초기화 완료"));
}

bool MainWindow::handleReadOnlyBlocked(const QString &stopReason)
{
    if (!m_storageManager->isReadOnly()) {
        return false;
    }

    const QString summary = BackupCoordinator::readOnlySummary(m_storageManager->storageIssue());
    m_resumeManager->markStopped(stopReason, summary);
    statusBar()->showMessage(summary);
    return true;
}

bool MainWindow::handleVerificationBlockedByActiveOperation()
{
    if (!hasActiveOperation()) {
        return false;
    }

    QMessageBox::warning(this,
                         QStringLiteral("검증 불가"),
                         BackupCoordinator::verificationBlockedSummary(
                             QStringList{QStringLiteral("백업 실행 중에는 백업 검증을 수행할 수 없습니다."),
                                         QStringLiteral("먼저 중단 후 정지 완료 상태에서 다시 시도해 주세요.")}));
    return true;
}

void MainWindow::handleSeedBusyStateChanged(bool busy)
{
    m_seedBusy = busy;
    updateOperationState();
}

void MainWindow::handleArticleBusyStateChanged(bool busy)
{
    m_articleBusy = busy;
    if (!busy && (m_runCommentBackupAfterArticle || m_pipelineTransitioning)) {
        return;
    }
    updateOperationState();
}

void MainWindow::handleCommentBusyStateChanged(bool busy)
{
    m_commentBusy = busy;
    if (busy) {
        m_pipelineTransitioning = false;
    }
    updateOperationState();
}

bool MainWindow::prepareWritableOperation()
{
    m_userStopRequested = false;
    updateOperationState();
    return !handleReadOnlyBlocked(QStringLiteral("read_only"));
}

void MainWindow::handleProbeRequested()
{
    if (!prepareWritableOperation()) {
        return;
    }
    startSeedFetchPhase(QStringLiteral("probe"),
                        QStringLiteral("엔드포인트 탐침 시작"),
                        true);
}

void MainWindow::handleAnalyzeRequested()
{
    if (!prepareWritableOperation()) {
        return;
    }
    startSeedFetchPhase(QStringLiteral("seed_analyze"),
                        QStringLiteral("myArticle seed 분석 시작"),
                        false);
}

void MainWindow::handleFullBackupRequested()
{
    if (!prepareWritableOperation()) {
        return;
    }
    startArticleBackupPhase(QStringLiteral("full_backup"),
                          QStringLiteral("전체 백업 시작"),
                          false,
                          true);
}

void MainWindow::handleIncrementalBackupRequested()
{
    if (!prepareWritableOperation()) {
        return;
    }
    startArticleBackupPhase(QStringLiteral("incremental_backup"),
                          QStringLiteral("증분 백업 시작"),
                          true,
                          true);
}

void MainWindow::handleResumeRequested()
{
    startResumeFlow();
}

void MainWindow::handleRetryFailedRequested()
{
    if (hasActiveOperation()) {
        showBusyWarningDialog(QStringLiteral("실행 중"), QStringLiteral("failed 재시도를"));
        return;
    }
    if (!prepareWritableOperation()) {
        return;
    }

    const FailedRetryResult result = m_storageManager->retryFailedJobs(true);
    const QString summary = QStringLiteral("failed retry prepare: found=%1 requeued(article=%2, comment=%3) skipped=%4")
                                .arg(result.foundFailedCount)
                                .arg(result.requeuedArticleCount)
                                .arg(result.requeuedCommentCount)
                                .arg(result.skippedCount);
    appendWorkerLog(QStringLiteral("retry_failed"), QStringLiteral("info"), summary);

    QMap<QString, int> skippedReasonCounts;
    for (const FailedRetrySkippedItem &skipped : result.skipped) {
        skippedReasonCounts[skipped.reason.isEmpty() ? QStringLiteral("unknown") : skipped.reason] += 1;
    }
    for (auto it = skippedReasonCounts.cbegin(); it != skippedReasonCounts.cend(); ++it) {
        appendWorkerLog(QStringLiteral("retry_failed"),
                        QStringLiteral("info"),
                        QStringLiteral("skip reason: %1 count=%2").arg(it.key()).arg(it.value()));
    }

    if (result.requeuedArticleKeys.isEmpty() && result.requeuedCommentKeys.isEmpty()) {
        const QString message = QStringLiteral("재시도 가능한 failed 항목이 없습니다.");
        m_resumeManager->markStopped(QStringLiteral("none"), message);
        statusBar()->showMessage(message);
        return;
    }

    const QString startSummary = QStringLiteral("failed 재시도 시작 | article=%1 comment=%2 skipped=%3")
                                     .arg(result.requeuedArticleCount)
                                     .arg(result.requeuedCommentCount)
                                     .arg(result.skippedCount);

    if (!result.requeuedArticleKeys.isEmpty()) {
        startFailedRetryArticlePhase(startSummary,
                                     result.requeuedArticleKeys,
                                     result.requeuedCommentKeys);
        return;
    }

    startFailedRetryCommentPhase(startSummary,
                                 result.requeuedCommentKeys);
}

void MainWindow::handleDryRunRequested()
{
    if (!prepareWritableOperation()) {
        return;
    }
    prepareSeedPhase(QStringLiteral("dry_run"),
                     QStringLiteral("dry run 준비"));
}

void MainWindow::handleStopRequested()
{
    if (!hasActiveOperation()) {
        statusBar()->showMessage(BackupCoordinator::noRunningOperationMessage());
        return;
    }

    m_userStopRequested = true;
    m_resumeManager->markCheckpoint();
    m_resumeManager->markStopped(QStringLiteral("user_stop_requested"),
                                 BackupCoordinator::stopRequestSummary());
    m_progressTracker->setEtaText(QStringLiteral("stopping"));
    m_progressTracker->setSpeedText(QStringLiteral("중단 요청됨"));
    m_progressTracker->markCheckpoint();
    m_progressTracker->markAutoSaved();
    m_seedFetcher->requestStop();
    m_articleBackupWorker->requestStop();
    m_commentBackupWorker->requestStop();
    updateOperationState();
    statusBar()->showMessage(BackupCoordinator::stopRequestedStatusMessage());
}

void MainWindow::handleVerifyBackupRequested()
{
    if (handleVerificationBlockedByActiveOperation()) {
        return;
    }

    showVerificationResult(m_storageManager->verifyLocalBackup(true));
}

void MainWindow::handleResetLocalDataRequested()
{
    if (hasActiveOperation(false)) {
        showBusyWarningDialog(QStringLiteral("실행 중"), QStringLiteral("로컬 백업 데이터 초기화를"));
        return;
    }

    performLocalDataReset();
}

void MainWindow::startPlaceholderPhase(const QString &phaseName,
                                       const QString &resumeSummary,
                                       int overallPercent,
                                       int phasePercent,
                                       bool estimated)
{
    Q_UNUSED(overallPercent);
    Q_UNUSED(phasePercent);
    applyPhaseSetup(BackupCoordinator::phaseStart(phaseName,
                                                  resumeSummary,
                                                  QStringLiteral("park"),
                                                  m_webSessionManager->myArticlesUrl().toString(),
                                                  QStringLiteral("대기 중"),
                                                  QStringLiteral("estimated"),
                                                  estimated));
}

void MainWindow::syncProgressCountsFromStorage()
{
    const ProgressCountsSummary counts = m_storageManager->progressCounts();
    m_progressTracker->setCounts(counts.discovered,
                                 counts.queued,
                                 counts.running,
                                 counts.retryWait,
                                 counts.partial,
                                 counts.done,
                                 counts.failed,
                                 counts.skipped,
                                 counts.tombstone);
    recomputeProgressPercentages();
}

void MainWindow::recomputeProgressPercentages()
{
    const ProgressSnapshot snapshot = m_progressTracker->snapshot();
    const BackupCoordinator::PhaseProgressResult progress = BackupCoordinator::progressFromState(
        snapshot.phaseName,
        m_seedBusy,
        m_articleBusy,
        m_commentBusy,
        m_storageManager->hasIncompleteSeedAnalysis(),
        m_storageManager->nextSeedAnalysisPageNo(),
        m_storageManager->lastSeedAnalysisPageNo(),
        m_storageManager->jobStatusCounts(),
        snapshot.overallPercent,
        snapshot.phasePercent);
    m_progressTracker->setPercentages(progress.overallPercent, progress.phasePercent);
}

void MainWindow::maybeAutoResume()
{
    // Intentionally disabled: startup auto-resume caused the app to reopen in a
    // running state after manual stop or normal restart. Resume must be explicit.
}

void MainWindow::startResumeFlow()
{
    if (hasActiveOperation()) {
        showBusyWarningDialog(QStringLiteral("실행 중"), QStringLiteral("백업 재개를"));
        return;
    }

    m_userStopRequested = false;
    updateOperationState();

    BackupVerificationReport verification;
    if (!prepareResumeVerification(&verification)) {
        return;
    }

    QString summary;
    int pendingComments = 0;
    const BackupCoordinator::ResumeTarget target = resolveResumeTarget(verification,
                                                                       &summary,
                                                                       &pendingComments);
    if (target == BackupCoordinator::ResumeTarget::None) {
        m_resumeManager->markStopped(QStringLiteral("none"), QStringLiteral("재개할 작업 없음"));
        statusBar()->showMessage(QStringLiteral("재개할 작업 없음"));
        return;
    }

    const ProgressSnapshot snapshot = m_progressTracker->snapshot();
    beginResumeTracking(summary,
                        snapshot.phaseName.isEmpty() ? QStringLiteral("resume_pending") : snapshot.phaseName);
    startResumeTarget(target, summary, pendingComments);
}

void MainWindow::prepareSeedPhase(const QString &phaseName, const QString &summary)
{
    applyPhaseSetup(BackupCoordinator::phaseStart(phaseName,
                                                  summary,
                                                  QStringLiteral("park"),
                                                  m_webSessionManager->myArticlesUrl().toString()));
}

void MainWindow::startSeedFetchPhase(const QString &phaseName, const QString &summary, bool probeMode)
{
    prepareSeedPhase(phaseName, summary);
    if (probeMode) {
        m_seedFetcher->fetchProbePage();
    } else {
        m_seedFetcher->fetchInitialSeedPages();
    }
}

void MainWindow::startSeedResumePhase()
{
    const QString seedSummary = BackupCoordinator::seedResumeSummary(m_storageManager->nextSeedAnalysisPageNo(),
                                                                    m_storageManager->lastSeedAnalysisPageNo());
    prepareSeedPhase(QStringLiteral("resume_seed_analyze"), seedSummary);
    m_seedFetcher->resumeSeedPages();
}

void MainWindow::startArticleBackupPhase(const QString &phaseName, const QString &summary, bool incrementalMode, bool continueWithComments)
{
    applyPhaseSetup(BackupCoordinator::phaseStart(phaseName,
                                                  summary,
                                                  QStringLiteral("park"),
                                                  m_webSessionManager->myArticlesUrl().toString()));
    m_failedRetryMode = false;
    m_retryCommentRecordKeys.clear();
    m_runCommentBackupAfterArticle = continueWithComments;
    m_incrementalCommentMode = incrementalMode;
    if (incrementalMode) {
        m_articleBackupWorker->startIncrementalBackup();
    } else {
        m_articleBackupWorker->startFullBackup();
    }
}

void MainWindow::startCommentBackupPhase(const QString &phaseName, const QString &summary, bool incrementalMode)
{
    applyPhaseSetup(BackupCoordinator::phaseStart(phaseName,
                                                  summary,
                                                  QStringLiteral("comment"),
                                                  QStringLiteral("comment_thread")));
    m_failedRetryMode = false;
    m_retryCommentRecordKeys.clear();
    m_runCommentBackupAfterArticle = false;
    m_incrementalCommentMode = incrementalMode;
    if (incrementalMode) {
        m_commentBackupWorker->startIncrementalBackup();
    } else {
        m_commentBackupWorker->startFullBackup();
    }
}

void MainWindow::startFailedRetryArticlePhase(const QString &summary,
                                              const QStringList &articleRecordKeys,
                                              const QStringList &commentRecordKeys)
{
    applyPhaseSetup(BackupCoordinator::phaseStart(QStringLiteral("incremental_backup"),
                                                  summary,
                                                  QStringLiteral("park"),
                                                  m_webSessionManager->myArticlesUrl().toString()));
    m_failedRetryMode = true;
    m_retryCommentRecordKeys = commentRecordKeys;
    m_runCommentBackupAfterArticle = !m_retryCommentRecordKeys.isEmpty();
    m_incrementalCommentMode = true;
    m_articleBackupWorker->startFailedRetryBackup(articleRecordKeys);
}

void MainWindow::startFailedRetryCommentPhase(const QString &summary,
                                              const QStringList &commentRecordKeys)
{
    applyPhaseSetup(BackupCoordinator::phaseStart(QStringLiteral("resume_comment_backup"),
                                                  summary,
                                                  QStringLiteral("comment"),
                                                  QStringLiteral("comment_thread")));
    m_failedRetryMode = true;
    m_retryCommentRecordKeys.clear();
    m_runCommentBackupAfterArticle = false;
    m_incrementalCommentMode = true;
    m_commentBackupWorker->startFailedRetryBackup(commentRecordKeys);
}

void MainWindow::transitionToCommentPhase(const QString &summary)
{
    m_pipelineTransitioning = true;
    applyPhaseSetup(BackupCoordinator::commentTransition(summary));
    m_logStatusWidget->appendRequestLogLine(summary);
    updateOperationState();
    if (m_failedRetryMode && !m_retryCommentRecordKeys.isEmpty()) {
        m_commentBackupWorker->startFailedRetryBackup(m_retryCommentRecordKeys);
    } else if (m_incrementalCommentMode) {
        m_commentBackupWorker->startIncrementalBackup();
    } else {
        m_commentBackupWorker->startFullBackup();
    }
    if (!m_commentBackupWorker->isBusy()) {
        m_pipelineTransitioning = false;
        updateOperationState();
    }
}

void MainWindow::startResumeTarget(BackupCoordinator::ResumeTarget target, const QString &summary, int pendingComments)
{
    if (target == BackupCoordinator::ResumeTarget::Article) {
        startArticleBackupPhase(QStringLiteral("resume_article_backup"),
                                summary,
                                true,
                                pendingComments > 0);
        return;
    }

    if (target == BackupCoordinator::ResumeTarget::Comment) {
        startCommentBackupPhase(QStringLiteral("resume_comment_backup"),
                                summary,
                                true);
        return;
    }

    if (target == BackupCoordinator::ResumeTarget::Seed) {
        startSeedResumePhase();
        return;
    }

    m_resumeManager->markStopped(QStringLiteral("none"), QStringLiteral("재개할 작업 없음"));
}

void MainWindow::appendVerificationLog(const BackupVerificationReport &report)
{
    if (m_storageManager->isReadOnly()) {
        return;
    }

    m_storageManager->appendLogEvent(QStringLiteral("verify"),
                                     report.errorCount > 0 ? QStringLiteral("error") : QStringLiteral("info"),
                                     BackupCoordinator::verificationLogSummary(report));
    for (const BackupVerificationIssue &issue : report.issues.mid(0, 20)) {
        m_storageManager->appendLogEvent(QStringLiteral("verify"),
                                         issue.severity == QStringLiteral("error") ? QStringLiteral("error")
                                                                                   : QStringLiteral("info"),
                                         BackupCoordinator::verificationIssueLogLine(issue));
    }
}

void MainWindow::showVerificationResult(const BackupVerificationReport &report)
{
    const QString headline = BackupCoordinator::verificationHeadline(report);
    const QStringList detailLines = BackupCoordinator::verificationDetailLines(report, 30);

    appendVerificationLog(report);

    QMessageBox dialog(verificationDialogIconFromSeverity(BackupCoordinator::verificationDialogSeverity(report)),
                       QStringLiteral("백업 검증"),
                       BackupCoordinator::verificationDialogText(report),
                       QMessageBox::Ok,
                       this);
    if (!detailLines.isEmpty()) {
        dialog.setDetailedText(detailLines.join(QLatin1Char('\n')));
    }
    dialog.exec();

    statusBar()->showMessage(headline);
}

void MainWindow::bindWorkerSignals()
{
    bindSeedFetcherSignals();
    bindArticleWorkerSignals();
    bindCommentWorkerSignals();
}

void MainWindow::bindSeedFetcherSignals()
{
    connect(m_seedFetcher, &MyArticleSeedFetcher::logMessage, this, &MainWindow::handleSeedLogMessage);
    connect(m_seedFetcher, &MyArticleSeedFetcher::errorMessage, this, &MainWindow::handleSeedErrorMessage);
    connect(m_seedFetcher, &MyArticleSeedFetcher::seedPageReady, this, &MainWindow::handleSeedPageStored);
    connect(m_seedFetcher, &MyArticleSeedFetcher::pageParsed, this, [this](SeedPageType type,
                                                                            int pageNo,
                                                                            int itemCount,
                                                                            int lastPageNo,
                                                                            const QString &parserVersion) {
        Q_UNUSED(lastPageNo);
        handleSeedPageParsed(type, pageNo, itemCount, parserVersion);
    });
    connect(m_seedFetcher, &MyArticleSeedFetcher::finished, this, &MainWindow::handleSeedFinished);
    connect(m_seedFetcher, &MyArticleSeedFetcher::stopped, this, &MainWindow::handleSeedStopped);
}

void MainWindow::bindArticleWorkerSignals()
{
    connect(m_articleBackupWorker, &ArticleBackupWorker::logMessage, this, &MainWindow::handleArticleLogMessage);
    connect(m_articleBackupWorker, &ArticleBackupWorker::errorMessage, this, &MainWindow::handleArticleErrorMessage);
    connect(m_articleBackupWorker, &ArticleBackupWorker::articleStored, this, &MainWindow::handleArticleStored);
    connect(m_articleBackupWorker, &ArticleBackupWorker::finished, this, &MainWindow::handleArticleFinished);
    connect(m_articleBackupWorker, &ArticleBackupWorker::stopped, this, &MainWindow::handleArticleStopped);
}

void MainWindow::bindCommentWorkerSignals()
{
    connect(m_commentBackupWorker, &CommentBackupWorker::logMessage, this, &MainWindow::handleCommentLogMessage);
    connect(m_commentBackupWorker, &CommentBackupWorker::errorMessage, this, &MainWindow::handleCommentErrorMessage);
    connect(m_commentBackupWorker, &CommentBackupWorker::commentStored, this, &MainWindow::handleCommentStored);
    connect(m_commentBackupWorker, &CommentBackupWorker::finished, this, &MainWindow::handleCommentFinished);
    connect(m_commentBackupWorker, &CommentBackupWorker::stopped, this, &MainWindow::handleCommentStopped);
}

void MainWindow::handleSeedPageStored(const SeedPageSnapshot &snapshot)
{
    if (!m_storageManager->upsertSeedPage(snapshot)) {
        appendLogLineBySeverity(
            BackupCoordinator::seedPageUpsertErrorText(toString(snapshot.type), snapshot.pageNo),
            true);
        return;
    }
    appendLogLineBySeverity(
        BackupCoordinator::seedPageStoredLogText(toString(snapshot.type), snapshot.pageNo, snapshot.entryCount),
        false);
}

void MainWindow::handleSeedPageParsed(SeedPageType type, int pageNo, int itemCount, const QString &parserVersion)
{
    handleStoredEntityProgressByLabels(QStringLiteral("%1 page %2").arg(toString(type)).arg(pageNo),
                                     QStringLiteral("mypage/myArticle"),
                                     QStringLiteral("1 page / request"),
                                     BackupCoordinator::seedPageSummaryLogText(toString(type), pageNo, itemCount, parserVersion));
}

void MainWindow::handleSeedLogMessage(const QString &message)
{
    handleNamedWorkerLog(QStringLiteral("seed"), message, false);
}

void MainWindow::handleSeedErrorMessage(const QString &message)
{
    handleNamedWorkerLog(QStringLiteral("seed"), message, true);
}

void MainWindow::handleSeedFinished(bool success, const QString &summary)
{
    const ProgressSnapshot snapshot = m_progressTracker->snapshot();
    const bool fromResumeSeed = (snapshot.phaseName == QStringLiteral("resume_seed_analyze"));
    if (success && fromResumeSeed) {
        const int pendingArticles = m_storageManager->pendingJobCount(QStringLiteral("article"));
        const int pendingComments = m_storageManager->pendingJobCount(QStringLiteral("comment"));
        if (pendingArticles > 0 || pendingComments > 0) {
            const QString resumeSummary = BackupCoordinator::resumeSummary(pendingArticles, pendingComments);
            startResumeTarget(pendingArticles > 0
                                  ? BackupCoordinator::ResumeTarget::Article
                                  : BackupCoordinator::ResumeTarget::Comment,
                              resumeSummary,
                              pendingComments);
            return;
        }
    }

    finalizeSeedPhaseCompletion(success, summary);
}

void MainWindow::handleSeedStopped(const QString &summary)
{
    handleWorkerStopped(summary, true, false);
}

void MainWindow::handleArticleLogMessage(const QString &message)
{
    handleNamedWorkerLog(QStringLiteral("article"), message, false);
}

void MainWindow::handleArticleErrorMessage(const QString &message)
{
    handleNamedWorkerLog(QStringLiteral("article"), message, true);
}

void MainWindow::handleArticleStored(const QString &articleSn, int revisionNo, int imageCount)
{
    handleStoredEntityProgressByLabels(QStringLiteral("article %1").arg(articleSn),
                                     QStringLiteral("detail fetch"),
                                     QStringLiteral("article stored"),
                                     BackupCoordinator::articleStoredLogText(articleSn, revisionNo, imageCount));
}

void MainWindow::handleArticleFinished(bool success, const QString &summary)
{
    if (m_userStopRequested) {
        handleArticleUserStopAfterFinish(summary);
        return;
    }
    m_userStopRequested = false;
    const bool continueWithComment = success && m_runCommentBackupAfterArticle;
    if (continueWithComment) {
        transitionToCommentPhase(summary);
        return;
    }
    finalizeStandardWorkerPhase(success, summary, true, true);
}

void MainWindow::handleArticleStopped(const QString &summary)
{
    handleWorkerStopped(summary, true, true);
}

void MainWindow::handleCommentLogMessage(const QString &message)
{
    handleNamedWorkerLog(QStringLiteral("comment"), message, false);
}

void MainWindow::handleCommentErrorMessage(const QString &message)
{
    handleNamedWorkerLog(QStringLiteral("comment"), message, true);
}

void MainWindow::handleCommentStored(const QString &commentSn, int revisionNo)
{
    handleStoredEntityProgressByLabels(QStringLiteral("comment %1").arg(commentSn),
                                     QStringLiteral("comment fragment fetch"),
                                     QStringLiteral("comment stored"),
                                     BackupCoordinator::commentStoredLogText(commentSn, revisionNo));
}

void MainWindow::handleCommentFinished(bool success, const QString &summary)
{
    finalizeStandardWorkerPhase(success, summary, true, true);
}

void MainWindow::handleCommentStopped(const QString &summary)
{
    handleWorkerStopped(summary, true, true);
}

void MainWindow::applyPhaseSetup(const BackupCoordinator::PhaseSetupResult &result)
{
    m_progressTracker->setPhaseName(result.phaseName, result.estimated);
    m_progressTracker->setCurrentTarget(result.currentEntity, result.currentUrl);
    m_progressTracker->setPercentages(0, 0);
    syncProgressCountsFromStorage();
    m_progressTracker->setEtaText(result.etaText);
    m_progressTracker->setSpeedText(result.speedText);
    m_progressTracker->markCheckpoint();
    m_progressTracker->markAutoSaved();
    m_resumeManager->markCheckpoint();
    m_resumeManager->markStopped(QStringLiteral("running"), result.resumeSummary);
}

void MainWindow::applyStoredProgressUpdate(const BackupCoordinator::PhaseSetupResult &result)
{
    m_progressTracker->setCurrentTarget(result.currentEntity, result.currentUrl);
    syncProgressCountsFromStorage();
    m_progressTracker->setEtaText(result.etaText);
    m_progressTracker->setSpeedText(result.speedText);
    m_progressTracker->markCheckpoint();
    m_progressTracker->markAutoSaved();
    m_resumeManager->markCheckpoint();
}

void MainWindow::handleStoredEntityProgress(const BackupCoordinator::PhaseSetupResult &result, const QString &logLine)
{
    applyStoredProgressUpdate(result);
    m_logStatusWidget->appendRequestLogLine(logLine);
}

void MainWindow::handleStoredEntityProgressByLabels(const QString &entityLabel,
                                                   const QString &fetchLabel,
                                                   const QString &speedText,
                                                   const QString &logLine)
{
    handleStoredEntityProgress(BackupCoordinator::storedProgress(entityLabel, fetchLabel, speedText),
                               logLine);
}

void MainWindow::appendLogLineBySeverity(const QString &message, bool isError)
{
    if (isError) {
        m_logStatusWidget->appendErrorLogLine(message);
    } else {
        m_logStatusWidget->appendRequestLogLine(message);
    }
}

void MainWindow::handleNamedWorkerLog(const QString &source, const QString &message, bool isError)
{
    appendWorkerLog(source,
                    isError ? QStringLiteral("error") : QStringLiteral("info"),
                    message);
}

void MainWindow::appendWorkerLog(const QString &source, const QString &level, const QString &message)
{
    const bool isError = (level == QStringLiteral("error"));
    m_storageManager->appendLogEvent(source, level, message);
    appendLogLineBySeverity(message, isError);
}

void MainWindow::applyCompletionResult(const BackupCoordinator::CompletionResult &result)
{
    const ProgressSnapshot snapshot = m_progressTracker->snapshot();
    const bool backupCompleted = (result.stopReason == QStringLiteral("none"))
        && isBackupCompletionPhase(snapshot.phaseName);

    syncProgressCountsFromStorage();
    m_progressTracker->setEtaText(result.etaText);
    m_progressTracker->setSpeedText(result.speedText);
    m_progressTracker->markCheckpoint();
    m_progressTracker->markAutoSaved();
    m_resumeManager->markStopped(result.stopReason, result.stopSummary);
    appendLogLineBySeverity(result.logLine, result.logAsError);

    if (result.switchToLogin) {
        m_tabWidget->setCurrentWidget(m_loginWidget);
        statusBar()->showMessage(result.stopSummary);
        return;
    }

    statusBar()->showMessage(result.stopSummary);
    if (backupCompleted) {
        QMessageBox::information(this,
                                 QStringLiteral("백업 완료"),
                                 QStringLiteral("백업 작업이 완료되었습니다.\n\n%1").arg(result.stopSummary));
    }
}

void MainWindow::completeOperation(const BackupCoordinator::CompletionResult &result,
                                   bool resetUserStop,
                                   bool clearCommentFlow,
                                   bool clearTransition)
{
    if (resetUserStop) {
        m_userStopRequested = false;
    }
    if (clearCommentFlow) {
        m_runCommentBackupAfterArticle = false;
        m_failedRetryMode = false;
        m_retryCommentRecordKeys.clear();
    }
    if (clearTransition) {
        m_pipelineTransitioning = false;
    }
    updateOperationState();
    applyCompletionResult(result);
}

void MainWindow::finalizeStandardWorkerPhase(bool success, const QString &summary, bool clearCommentFlow, bool clearTransition)
{
    completeOperation(BackupCoordinator::phaseCompletion(success, summary),
                      true,
                      clearCommentFlow,
                      clearTransition);
}

void MainWindow::handleWorkerStopped(const QString &summary, bool clearCommentFlow, bool clearTransition)
{
    completeOperation(BackupCoordinator::userStop(summary),
                      true,
                      clearCommentFlow,
                      clearTransition);
}

void MainWindow::finalizeSeedPhaseCompletion(bool success, const QString &summary)
{
    completeOperation(BackupCoordinator::seedCompletion(success, summary),
                      true,
                      false,
                      false);
}

void MainWindow::handleArticleUserStopAfterFinish(const QString &summary)
{
    completeOperation(BackupCoordinator::articleStopAfterFinish(summary),
                      true,
                      true,
                      true);
}

bool MainWindow::hasActiveOperation(bool includeTransition) const
{
    return m_seedBusy || m_articleBusy || m_commentBusy || (includeTransition && m_pipelineTransitioning);
}

void MainWindow::showBusyWarningDialog(const QString &title, const QString &operationName)
{
    QMessageBox::warning(this, title, BackupCoordinator::busyWarningText(operationName));
}

void MainWindow::updateOperationState()
{
    m_executionWidget->setOperationRunning(hasActiveOperation());
    m_executionWidget->setStopRequested(m_userStopRequested);
    refreshStatusBar();
}

void MainWindow::refreshStatusBar()
{
    const ProgressSnapshot snapshot = m_progressTracker->snapshot();
    statusBar()->showMessage(QStringLiteral("phase=%1 | progress=%2%% | session=%3 | storage=%4%5")
                                 .arg(snapshot.phaseName)
                                 .arg(snapshot.overallPercent)
                                 .arg(m_webSessionManager->stateSummary())
                                 .arg(m_storageManager->storageModeSummary())
                                 .arg(m_userStopRequested ? QStringLiteral(" | stop=requested") : QString()));
}
