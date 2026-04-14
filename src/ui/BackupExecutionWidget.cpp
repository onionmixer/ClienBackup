#include "ui/BackupExecutionWidget.h"

#include "core/ProgressTracker.h"
#include "core/ResumeManager.h"
#include "core/StorageManager.h"

#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMap>
#include <QProgressBar>
#include <QPushButton>
#include <QSizePolicy>
#include <QSplitter>
#include <QVBoxLayout>

namespace {
QString statusColor(const QString &status)
{
    if (status == QStringLiteral("done")) {
        return QStringLiteral("#1b7f3b");
    }
    if (status == QStringLiteral("running")) {
        return QStringLiteral("#0057b8");
    }
    if (status == QStringLiteral("retry_wait")) {
        return QStringLiteral("#b26a00");
    }
    if (status == QStringLiteral("failed")) {
        return QStringLiteral("#b42318");
    }
    if (status == QStringLiteral("queued")) {
        return QStringLiteral("#6b7280");
    }
    return QStringLiteral("#444444");
}

QString statusBadgeHtml(const QString &status)
{
    return QStringLiteral(
               "<span style=\"display:inline-block; padding:2px 8px; border-radius:10px; "
               "background:%1; color:white; font-weight:600;\">%2</span>")
        .arg(statusColor(status), status.toHtmlEscaped());
}

QString queueSummaryHtml(const QMap<QString, int> &counts)
{
    const int queued = counts.value(QStringLiteral("queued"));
    const int running = counts.value(QStringLiteral("running"));
    const int retryWait = counts.value(QStringLiteral("retry_wait"));
    const int done = counts.value(QStringLiteral("done"));
    const int failed = counts.value(QStringLiteral("failed"));
    const int pending = queued + running + retryWait;

    return QStringLiteral("%1 %2 %3 %4 %5 <span style=\"color:#222; font-weight:600;\">pending=%6</span>")
        .arg(statusBadgeHtml(QStringLiteral("queued")) + QStringLiteral(" ") + QString::number(queued),
             statusBadgeHtml(QStringLiteral("running")) + QStringLiteral(" ") + QString::number(running),
             statusBadgeHtml(QStringLiteral("retry_wait")) + QStringLiteral(" ") + QString::number(retryWait),
             statusBadgeHtml(QStringLiteral("done")) + QStringLiteral(" ") + QString::number(done),
             statusBadgeHtml(QStringLiteral("failed")) + QStringLiteral(" ") + QString::number(failed),
             QString::number(pending));
}

QString infoCardHtml(const QString &title, const QString &body, const QString &accent, const QString &background)
{
    return QStringLiteral(
               "<div style=\"border:1px solid %1; background:%2; border-radius:8px; padding:10px 12px;\">"
               "<div style=\"font-weight:700; color:%1; margin-bottom:6px;\">%3</div>"
               "<div style=\"color:#222; line-height:1.45;\">%4</div>"
               "</div>")
        .arg(accent, background, title.toHtmlEscaped(), body);
}

QString resumeTargetText(const QString &target)
{
    if (target == QStringLiteral("seed")) {
        return QStringLiteral("seed 분석");
    }
    if (target == QStringLiteral("article")) {
        return QStringLiteral("article 백업");
    }
    if (target == QStringLiteral("comment")) {
        return QStringLiteral("comment thread 백업");
    }
    return QStringLiteral("-");
}
}

BackupExecutionWidget::BackupExecutionWidget(ProgressTracker *progressTracker,
                                             ResumeManager *resumeManager,
                                             StorageManager *storageManager,
                                             QWidget *parent)
    : QWidget(parent)
    , m_progressTracker(progressTracker)
    , m_resumeManager(resumeManager)
    , m_storageManager(storageManager)
{
    m_probeButton = new QPushButton(QStringLiteral("엔드포인트 탐침 시작"));
    m_analyzeButton = new QPushButton(QStringLiteral("내 park 데이터 분석"));
    m_fullBackupButton = new QPushButton(QStringLiteral("전체 백업 시작"));
    m_incrementalBackupButton = new QPushButton(QStringLiteral("Pending 백업 시작"));
    m_resumeButton = new QPushButton(QStringLiteral("백업 재개"));
    m_retryFailedButton = new QPushButton(QStringLiteral("failed 재시도"));
    m_dryRunButton = new QPushButton(QStringLiteral("Dry Run"));
    m_stopButton = new QPushButton(QStringLiteral("중단"));
    m_verifyBackupButton = new QPushButton(QStringLiteral("백업 검증"));
    m_resetLocalDataButton = new QPushButton(QStringLiteral("로컬 백업 초기화"));

    m_probeButton->setToolTip(QStringLiteral("서비스 구조와 엔드포인트를 가볍게 확인합니다."));
    m_analyzeButton->setToolTip(QStringLiteral("내가 작성한 park 글 목록을 처음부터 다시 분석합니다."));
    m_fullBackupButton->setToolTip(QStringLiteral("현재 seed 기준으로 article/comment 전체 백업을 다시 수행합니다."));
    m_incrementalBackupButton->setToolTip(QStringLiteral("job_queue 에 남아 있는 pending article/comment 백업만 시작합니다. seed 분석 재개는 하지 않습니다."));
    m_resumeButton->setToolTip(QStringLiteral("최신 백업 검증을 바탕으로 repair queue 를 재설정한 뒤, 필요한 단계(seed/article/comment)부터 재개합니다."));
    m_retryFailedButton->setToolTip(QStringLiteral("failed 상태 중 정책상 재시도 가능한 항목만 queued 로 되돌려 증분 백업을 시작합니다."));
    m_dryRunButton->setToolTip(QStringLiteral("실제 저장 없이 실행 가능 여부와 흐름만 점검합니다."));
    m_stopButton->setToolTip(QStringLiteral("현재 요청을 정리한 뒤 재개 가능한 상태로 안전하게 멈춥니다."));
    m_verifyBackupButton->setToolTip(QStringLiteral("local 백업 DB, revision JSON/HTML, image/media asset 파일의 정합성을 점검합니다."));
    m_resetLocalDataButton->setToolTip(QStringLiteral("backup root 아래의 로컬 백업 데이터를 초기화합니다."));

    auto *buttonRow1 = new QHBoxLayout;
    buttonRow1->addWidget(m_probeButton);
    buttonRow1->addWidget(m_analyzeButton);
    buttonRow1->addWidget(m_fullBackupButton);
    buttonRow1->addStretch(1);

    auto *buttonRow2 = new QHBoxLayout;
    buttonRow2->addWidget(m_incrementalBackupButton);
    buttonRow2->addWidget(m_resumeButton);
    buttonRow2->addWidget(m_retryFailedButton);
    buttonRow2->addWidget(m_dryRunButton);
    buttonRow2->addWidget(m_stopButton);
    buttonRow2->addStretch(1);

    auto *buttonRow3 = new QHBoxLayout;
    buttonRow3->addWidget(m_verifyBackupButton);
    buttonRow3->addWidget(m_resetLocalDataButton);
    buttonRow3->addStretch(1);

    m_overallProgress = new QProgressBar;
    m_phaseProgress = new QProgressBar;
    m_overallProgress->setRange(0, 100);
    m_phaseProgress->setRange(0, 100);

    m_phaseLabel = new QLabel;
    m_currentTargetLabel = new QLabel;
    m_countsLabel = new QLabel;
    m_etaLabel = new QLabel;
    m_speedLabel = new QLabel;
    m_checkpointLabel = new QLabel;
    m_resumeLabel = new QLabel;
    m_queueSummaryLabel = new QLabel;
    m_articleQueueSummaryLabel = new QLabel;
    m_commentQueueSummaryLabel = new QLabel;
    m_recentJobsLabel = new QLabel;
    m_storageModeLabel = new QLabel;
    m_backupRootLabel = new QLabel;
    m_verificationLabel = new QLabel;
    m_actionHintLabel = new QLabel;
    m_actionDetailLabel = new QLabel;
    m_queueSummaryLabel->setTextFormat(Qt::RichText);
    m_articleQueueSummaryLabel->setTextFormat(Qt::RichText);
    m_commentQueueSummaryLabel->setTextFormat(Qt::RichText);
    m_recentJobsLabel->setTextFormat(Qt::RichText);
    m_storageModeLabel->setTextFormat(Qt::RichText);
    m_verificationLabel->setTextFormat(Qt::RichText);
    m_actionHintLabel->setTextFormat(Qt::RichText);
    m_actionDetailLabel->setTextFormat(Qt::RichText);
    m_recentJobsLabel->setWordWrap(true);
    m_actionHintLabel->setWordWrap(true);
    m_actionDetailLabel->setWordWrap(true);
    m_countsLabel->setWordWrap(true);
    m_currentTargetLabel->setWordWrap(true);
    m_resumeLabel->setWordWrap(true);
    m_backupRootLabel->setWordWrap(true);
    m_storageModeLabel->setWordWrap(true);
    m_verificationLabel->setWordWrap(true);
    m_backupRootLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_currentTargetLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_resumeLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_storageModeLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_verificationLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    auto *controlGroup = new QGroupBox(QStringLiteral("작업 제어"));
    auto *controlLayout = new QVBoxLayout(controlGroup);
    controlLayout->addLayout(buttonRow1);
    controlLayout->addLayout(buttonRow2);
    controlLayout->addLayout(buttonRow3);
    controlLayout->addWidget(m_actionHintLabel);
    controlLayout->addWidget(m_actionDetailLabel);

    auto *statusGroup = new QGroupBox(QStringLiteral("실행 상태"));
    auto *grid = new QGridLayout(statusGroup);
    grid->addWidget(new QLabel(QStringLiteral("전체 진행률")), 0, 0);
    grid->addWidget(m_overallProgress, 0, 1);
    grid->addWidget(new QLabel(QStringLiteral("단계 진행률")), 1, 0);
    grid->addWidget(m_phaseProgress, 1, 1);
    grid->addWidget(new QLabel(QStringLiteral("현재 단계")), 2, 0);
    grid->addWidget(m_phaseLabel, 2, 1);
    grid->addWidget(new QLabel(QStringLiteral("현재 대상")), 3, 0);
    grid->addWidget(m_currentTargetLabel, 3, 1);
    grid->addWidget(new QLabel(QStringLiteral("카운트")), 4, 0);
    grid->addWidget(m_countsLabel, 4, 1);
    grid->addWidget(new QLabel(QStringLiteral("ETA")), 5, 0);
    grid->addWidget(m_etaLabel, 5, 1);
    grid->addWidget(new QLabel(QStringLiteral("속도")), 6, 0);
    grid->addWidget(m_speedLabel, 6, 1);

    auto *queueGroup = new QGroupBox(QStringLiteral("큐 / 최근 작업"));
    auto *queueLayout = new QGridLayout(queueGroup);
    queueLayout->addWidget(new QLabel(QStringLiteral("작업 큐 요약")), 0, 0);
    queueLayout->addWidget(m_queueSummaryLabel, 0, 1);
    queueLayout->addWidget(new QLabel(QStringLiteral("article 큐")), 1, 0);
    queueLayout->addWidget(m_articleQueueSummaryLabel, 1, 1);
    queueLayout->addWidget(new QLabel(QStringLiteral("comment 큐")), 2, 0);
    queueLayout->addWidget(m_commentQueueSummaryLabel, 2, 1);
    queueLayout->addWidget(new QLabel(QStringLiteral("최근 작업")), 3, 0);
    queueLayout->addWidget(m_recentJobsLabel, 3, 1);

    auto *metaGroup = new QGroupBox(QStringLiteral("실행 메타"));
    auto *metaLayout = new QGridLayout(metaGroup);
    metaLayout->addWidget(new QLabel(QStringLiteral("마지막 checkpoint")), 0, 0);
    metaLayout->addWidget(m_checkpointLabel, 0, 1);
    metaLayout->addWidget(new QLabel(QStringLiteral("재개 상태")), 1, 0);
    metaLayout->addWidget(m_resumeLabel, 1, 1);
    metaLayout->addWidget(new QLabel(QStringLiteral("스토리지 모드")), 2, 0);
    metaLayout->addWidget(m_storageModeLabel, 2, 1);
    metaLayout->addWidget(new QLabel(QStringLiteral("백업 루트")), 3, 0);
    metaLayout->addWidget(m_backupRootLabel, 3, 1);
    metaLayout->addWidget(new QLabel(QStringLiteral("최근 검증")), 4, 0);
    metaLayout->addWidget(m_verificationLabel, 4, 1);

    auto *leftPane = new QWidget;
    auto *leftLayout = new QVBoxLayout(leftPane);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->addWidget(controlGroup);
    leftLayout->addWidget(statusGroup, 1);

    auto *rightPane = new QWidget;
    auto *rightLayout = new QVBoxLayout(rightPane);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->addWidget(queueGroup);
    rightLayout->addWidget(metaGroup);
    rightLayout->addStretch(1);

    auto *splitter = new QSplitter(Qt::Horizontal);
    splitter->addWidget(leftPane);
    splitter->addWidget(rightPane);
    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 2);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(splitter, 1);

    connect(m_probeButton, &QPushButton::clicked, this, &BackupExecutionWidget::probeRequested);
    connect(m_analyzeButton, &QPushButton::clicked, this, &BackupExecutionWidget::analyzeRequested);
    connect(m_fullBackupButton, &QPushButton::clicked, this, &BackupExecutionWidget::fullBackupRequested);
    connect(m_incrementalBackupButton, &QPushButton::clicked, this, &BackupExecutionWidget::incrementalBackupRequested);
    connect(m_resumeButton, &QPushButton::clicked, this, &BackupExecutionWidget::resumeRequested);
    connect(m_retryFailedButton, &QPushButton::clicked, this, &BackupExecutionWidget::retryFailedRequested);
    connect(m_dryRunButton, &QPushButton::clicked, this, &BackupExecutionWidget::dryRunRequested);
    connect(m_stopButton, &QPushButton::clicked, this, &BackupExecutionWidget::stopRequested);
    connect(m_verifyBackupButton, &QPushButton::clicked, this, &BackupExecutionWidget::verifyBackupRequested);
    connect(m_resetLocalDataButton, &QPushButton::clicked, this, &BackupExecutionWidget::resetLocalDataRequested);
    connect(m_progressTracker, &ProgressTracker::snapshotChanged, this, &BackupExecutionWidget::updateFromSnapshot);
    connect(m_resumeManager, &ResumeManager::stateChanged, this, &BackupExecutionWidget::updateFromResumeState);
    connect(m_storageManager, &StorageManager::storageChanged, this, &BackupExecutionWidget::reloadJobSummary);
    connect(m_storageManager, &StorageManager::storageChanged, this, &BackupExecutionWidget::reloadStorageMode);

    updateFromSnapshot();
    updateFromResumeState();
    reloadJobSummary();
    reloadStorageMode();
}

void BackupExecutionWidget::updateFromSnapshot()
{
    const ProgressSnapshot snapshot = m_progressTracker->snapshot();
    m_overallProgress->setValue(snapshot.overallPercent);
    m_phaseProgress->setValue(snapshot.phasePercent);
    m_phaseLabel->setText(QStringLiteral("%1%2")
                              .arg(snapshot.phaseName)
                              .arg(snapshot.estimated ? QStringLiteral(" (estimated)") : QString()));
    m_currentTargetLabel->setText(QStringLiteral("%1 | %2").arg(snapshot.currentEntity, snapshot.currentUrl));
    m_countsLabel->setText(QStringLiteral("discovered=%1 queued=%2 running=%3 retry=%4 partial=%5\n"
                                          "done=%6 failed=%7 skipped=%8 tombstone=%9")
                               .arg(snapshot.discoveredCount)
                               .arg(snapshot.queuedCount)
                               .arg(snapshot.runningCount)
                               .arg(snapshot.retryWaitCount)
                               .arg(snapshot.partialCount)
                               .arg(snapshot.doneCount)
                               .arg(snapshot.failedCount)
                               .arg(snapshot.skippedCount)
                               .arg(snapshot.tombstoneCount));
    m_etaLabel->setText(snapshot.etaText);
    m_speedLabel->setText(snapshot.speedText);
    m_checkpointLabel->setText(snapshot.checkpointAt.isValid()
                                   ? snapshot.checkpointAt.toString(Qt::ISODate)
                                   : QStringLiteral("-"));
}

void BackupExecutionWidget::updateFromResumeState()
{
    const ResumeState state = m_resumeManager->state();
    m_resumeLabel->setText(QStringLiteral("%1 | stop=%2 | resume=%3")
                               .arg(state.resumeSummary,
                                    state.lastStopReason,
                                    state.lastResumeAt.isValid() ? state.lastResumeAt.toString(Qt::ISODate) : QStringLiteral("-")));
}

void BackupExecutionWidget::reloadJobSummary()
{
    QMap<QString, int> totals;
    QMap<QString, int> articleCounts;
    QMap<QString, int> commentCounts;
    const QList<JobStatusCountRecord> counts = m_storageManager->jobStatusCounts();
    for (const JobStatusCountRecord &record : counts) {
        totals[record.status] += record.count;
        if (record.jobType == QStringLiteral("article")) {
            articleCounts[record.status] += record.count;
        } else if (record.jobType == QStringLiteral("comment")) {
            commentCounts[record.status] += record.count;
        }
    }

    m_queueSummaryLabel->setText(queueSummaryHtml(totals));
    m_articleQueueSummaryLabel->setText(queueSummaryHtml(articleCounts));
    m_commentQueueSummaryLabel->setText(queueSummaryHtml(commentCounts));

    const QList<JobQueueRecord> jobs = m_storageManager->recentJobs(5, false);
    QStringList lines;
    for (const JobQueueRecord &job : jobs) {
        lines.append(QStringLiteral("%1 %2 <span style=\"color:#555;\">%3</span>")
                         .arg(statusBadgeHtml(job.status),
                              job.jobType.toHtmlEscaped(),
                              job.entityKey.toHtmlEscaped()));
    }
    m_recentJobsLabel->setText(lines.isEmpty() ? QStringLiteral("-") : lines.join(QStringLiteral("<br>")));
}

void BackupExecutionWidget::reloadStorageMode()
{
    m_readOnly = m_storageManager->isReadOnly();
    const QString color = m_readOnly ? QStringLiteral("#b42318") : QStringLiteral("#1b7f3b");
    const QString modeText = m_readOnly
        ? QStringLiteral("READ ONLY")
        : QStringLiteral("READ WRITE");
    m_storageModeLabel->setText(QStringLiteral("<span style=\"font-weight:700; color:%1;\">%2</span> <span style=\"color:#555;\">%3</span>")
                                    .arg(color, modeText, m_storageManager->storageIssue().toHtmlEscaped()));
    m_backupRootLabel->setText(m_storageManager->backupRoot().toHtmlEscaped());

    QFile verificationFile(m_storageManager->verificationReportPath());
    if (!verificationFile.exists() || !verificationFile.open(QIODevice::ReadOnly)) {
        m_verificationLabel->setText(QStringLiteral("<span style=\"color:#666;\">검증 기록 없음</span>"));
    } else {
        const QJsonDocument verificationDoc = QJsonDocument::fromJson(verificationFile.readAll());
        if (!verificationDoc.isObject()) {
            m_verificationLabel->setText(QStringLiteral("<span style=\"color:#b42318;\">검증 리포트 형식 오류</span>"));
        } else {
            const QJsonObject root = verificationDoc.object();
            const QString verifiedAt = root.value(QStringLiteral("verified_at")).toString();
            const int repairArticleCount = root.value(QStringLiteral("repair_article_count")).toInt();
            const int repairCommentCount = root.value(QStringLiteral("repair_comment_thread_count")).toInt();
            const int warningCount = root.value(QStringLiteral("warning_count")).toInt();
            const int errorCount = root.value(QStringLiteral("error_count")).toInt();
            const bool appliedToQueue = root.value(QStringLiteral("applied_to_queue")).toBool();
            const QString recommendedTarget = root.value(QStringLiteral("recommended_resume_target")).toString();
            const QJsonArray blockingErrors = root.value(QStringLiteral("blocking_errors")).toArray();

            QStringList parts;
            parts.append(QStringLiteral("<b>%1</b>").arg(verifiedAt.isEmpty() ? QStringLiteral("-") : verifiedAt.toHtmlEscaped()));
            parts.append(QStringLiteral("repair article=%1").arg(repairArticleCount));
            parts.append(QStringLiteral("repair comment=%1").arg(repairCommentCount));
            parts.append(QStringLiteral("warnings=%1").arg(warningCount));
            parts.append(QStringLiteral("errors=%1").arg(errorCount));
            parts.append(QStringLiteral("추천=%1").arg(resumeTargetText(recommendedTarget).toHtmlEscaped()));
            parts.append(QStringLiteral("queue 적용=%1").arg(appliedToQueue ? QStringLiteral("yes") : QStringLiteral("no")));
            if (!blockingErrors.isEmpty()) {
                parts.append(QStringLiteral("<span style=\"color:#b42318;\">blocking=%1</span>").arg(blockingErrors.size()));
            }

            m_verificationLabel->setText(parts.join(QStringLiteral("<br>")));
        }
    }

    const int pendingArticles = m_storageManager->pendingJobCount(QStringLiteral("article"));
    const int pendingComments = m_storageManager->pendingJobCount(QStringLiteral("comment"));
    const bool hasPending = (pendingArticles + pendingComments) > 0;

    const QString commonDetailBody = QStringLiteral(
        "1. <b>Pending 백업 시작</b>: 현재 job_queue 에 남아 있는 pending article/comment 만 바로 시작합니다.<br>"
        "2. <b>백업 재개</b>: 최신 백업 검증을 바탕으로 repair queue 를 재설정한 뒤 seed/article/comment 중 필요한 단계부터 이어갑니다.<br>"
        "3. <b>failed 재시도</b>: failed 상태 중 재시도 가능한 항목만 queue 에 재투입해 다시 실행합니다.");

    if (m_readOnly) {
        m_actionHintLabel->setText(infoCardHtml(
            QStringLiteral("읽기 전용 모드"),
            QStringLiteral("browse / log 는 가능하지만 새 백업 작업은 시작할 수 없습니다."),
            QStringLiteral("#b42318"),
            QStringLiteral("#fff5f4")));
        m_actionDetailLabel->setText(infoCardHtml(
            QStringLiteral("버튼 설명"),
            commonDetailBody,
            QStringLiteral("#516b82"),
            QStringLiteral("#f7fafc")));
    } else if (m_stopRequested) {
        m_actionHintLabel->setText(infoCardHtml(
            QStringLiteral("중단 요청됨"),
            QStringLiteral("현재 요청 또는 파일 저장을 정리한 뒤 자동으로 멈춥니다. 이후 이어받기를 사용할 수 있습니다."),
            QStringLiteral("#b42318"),
            QStringLiteral("#fff5f4")));
        m_actionDetailLabel->setText(infoCardHtml(
            QStringLiteral("권장 동작"),
            QStringLiteral("%1<br><br><span style=\"color:#555;\">현재는 새 시작보다 <b>정지 완료</b>를 기다린 뒤 <b>백업 재개</b>를 사용하는 편이 맞습니다.</span>")
                .arg(commonDetailBody),
            QStringLiteral("#8a5a00"),
            QStringLiteral("#fff8eb")));
    } else if (m_operationRunning) {
        m_actionHintLabel->setText(infoCardHtml(
            QStringLiteral("백업 실행 중"),
            QStringLiteral("중단 버튼을 누르면 현재 요청을 정리한 뒤 재개 가능한 상태로 멈춥니다."),
            QStringLiteral("#b26a00"),
            QStringLiteral("#fff8eb")));
        m_actionDetailLabel->setText(infoCardHtml(
            QStringLiteral("권장 동작"),
            QStringLiteral("%1<br><br><span style=\"color:#555;\">실행 중에는 새 시작 버튼보다 <b>중단</b> 또는 현재 진행 상태 확인이 우선입니다.</span>")
                .arg(commonDetailBody),
            QStringLiteral("#516b82"),
            QStringLiteral("#f7fafc")));
    } else if (hasPending) {
        m_actionHintLabel->setText(infoCardHtml(
            QStringLiteral("남아 있는 작업 있음"),
            QStringLiteral("현재 pending 작업이 남아 있습니다. article=%1, comment=%2")
                .arg(pendingArticles)
                .arg(pendingComments),
            QStringLiteral("#0057b8"),
            QStringLiteral("#eef6ff")));
        m_actionDetailLabel->setText(infoCardHtml(
            QStringLiteral("추천"),
            QStringLiteral("- 직전에 중단했거나 local backup 검증 후 복구가 필요하면 <b>백업 재개</b><br>"
                           "- seed 분석은 끝났고 남은 article/comment 만 바로 처리하려면 <b>Pending 백업 시작</b><br><br>%1")
                .arg(commonDetailBody),
            QStringLiteral("#1b7f3b"),
            QStringLiteral("#f2fbf5")));
    } else {
        m_actionHintLabel->setText(infoCardHtml(
            QStringLiteral("새 백업 시작 가능"),
            QStringLiteral("보통은 먼저 <b>내 park 데이터 분석</b>을 수행한 뒤, 필요하면 <b>Pending 백업 시작</b>을 사용하는 편이 안전합니다."),
            QStringLiteral("#1b7f3b"),
            QStringLiteral("#f2fbf5")));
        m_actionDetailLabel->setText(infoCardHtml(
            QStringLiteral("권장 순서"),
            QStringLiteral("1. <b>내 park 데이터 분석</b>으로 seed 를 갱신<br>"
                           "2. 필요하면 <b>Pending 백업 시작</b>으로 article/comment 백업 수행<br>"
                           "3. 작업이 끊기거나 local backup 검증 후 복구가 필요할 때 <b>백업 재개</b> 사용<br><br>%1")
                .arg(commonDetailBody),
            QStringLiteral("#516b82"),
            QStringLiteral("#f7fafc")));
    }

    refreshButtonState();
}

void BackupExecutionWidget::setOperationRunning(bool running)
{
    m_operationRunning = running;
    reloadStorageMode();
}

void BackupExecutionWidget::setStopRequested(bool requested)
{
    m_stopRequested = requested;
    reloadStorageMode();
}

void BackupExecutionWidget::refreshButtonState()
{
    const bool allowStart = !m_readOnly && !m_operationRunning;
    m_probeButton->setEnabled(allowStart);
    m_analyzeButton->setEnabled(allowStart);
    m_fullBackupButton->setEnabled(allowStart);
    m_incrementalBackupButton->setEnabled(allowStart);
    m_resumeButton->setEnabled(allowStart);
    m_retryFailedButton->setEnabled(allowStart);
    m_dryRunButton->setEnabled(allowStart);
    m_stopButton->setEnabled(!m_readOnly && m_operationRunning && !m_stopRequested);
    m_verifyBackupButton->setEnabled(!m_operationRunning);
    m_resetLocalDataButton->setEnabled(!m_readOnly && !m_operationRunning);
}
