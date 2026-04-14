#include "core/BackupStateResolver.h"
#include "core/BackupTypes.h"
#include "core/FailureReasonPolicy.h"
#include "core/RecordKey.h"
#include "core/ResponseClassifier.h"
#include "service/BackupCoordinator.h"

#include <QtTest>

class CoreHelperTests : public QObject
{
    Q_OBJECT

private slots:
    void recordKeyHelpers();
    void backupStateResolver();
    void backupCoordinator();
    void classifyResponses();
    void failureReasonPolicy();
};

void CoreHelperTests::recordKeyHelpers()
{
    QCOMPARE(RecordKey::article(QStringLiteral("19100001")), QStringLiteral("article:19100001"));
    QCOMPARE(RecordKey::comment(QStringLiteral("19100001"), QStringLiteral("15050001")),
             QStringLiteral("comment:19100001:15050001"));
    QCOMPARE(RecordKey::articleRevision(QStringLiteral("19100001"), 7),
             QStringLiteral("article:19100001#rev_0007"));
    QCOMPARE(RecordKey::commentRevision(QStringLiteral("19100001"), QStringLiteral("15050001"), 12),
             QStringLiteral("comment:19100001:15050001#rev_0012"));

    const RecordKeyParts article = RecordKey::parse(QStringLiteral("article:19100001#rev_0007"));
    QCOMPARE(article.kind, RecordKeyKind::Article);
    QCOMPARE(article.articleSn, QStringLiteral("19100001"));
    QCOMPARE(article.revisionNo, 7);
    QVERIFY(article.hasRevision);

    const RecordKeyParts comment = RecordKey::parse(QStringLiteral("comment:19100001:15050001#rev_0012"));
    QCOMPARE(comment.kind, RecordKeyKind::Comment);
    QCOMPARE(comment.articleSn, QStringLiteral("19100001"));
    QCOMPARE(comment.commentSn, QStringLiteral("15050001"));
    QCOMPARE(comment.revisionNo, 12);
    QVERIFY(comment.hasRevision);
}

void CoreHelperTests::backupStateResolver()
{
    BrowseRecord article;
    article.entityType = QStringLiteral("article");
    article.articleJobStatus = QStringLiteral("done");
    article.commentThreadJobStatus = QStringLiteral("queued");
    QCOMPARE(BackupStateResolver::effectiveBackupStatus(article), QStringLiteral("partial"));
    QCOMPARE(BackupStateResolver::effectiveJobStatus(article), QStringLiteral("queued"));
    QCOMPARE(BackupStateResolver::expandedBackupStatusText(article), QStringLiteral("article/backed_up + comment/queued"));
    QCOMPARE(BackupStateResolver::expandedJobStatusText(article), QStringLiteral("article:done / comment:queued"));

    article.commentThreadJobStatus = QStringLiteral("done");
    QCOMPARE(BackupStateResolver::effectiveBackupStatus(article), QStringLiteral("backed_up"));
    QCOMPARE(BackupStateResolver::effectiveJobStatus(article), QStringLiteral("done"));

    BrowseRecord comment;
    comment.entityType = QStringLiteral("comment");
    comment.statusText = QStringLiteral("backed_up");
    comment.jobStatus = QStringLiteral("done");
    QCOMPARE(BackupStateResolver::effectiveBackupStatus(comment), QStringLiteral("backed_up"));
    QCOMPARE(BackupStateResolver::effectiveJobStatus(comment), QStringLiteral("done"));
}

void CoreHelperTests::backupCoordinator()
{
    QCOMPARE(BackupCoordinator::percentFromRatio(0, 0), 0);
    QCOMPARE(BackupCoordinator::percentFromRatio(5, 10), 50);
    QVERIFY(BackupCoordinator::isSessionRecoverySummary(QStringLiteral("session recovery required: login")));
    QCOMPARE(BackupCoordinator::preferredResumeTarget(QStringLiteral("resume_seed_analyze"), QString(), true, 0, 0),
             BackupCoordinator::ResumeTarget::Seed);
    QCOMPARE(BackupCoordinator::preferredResumeTarget(QStringLiteral("resume_article_backup"), QString(), false, 3, 0),
             BackupCoordinator::ResumeTarget::Article);
    QCOMPARE(BackupCoordinator::preferredResumeTarget(QStringLiteral("resume_comment_backup"), QString(), false, 0, 2),
             BackupCoordinator::ResumeTarget::Comment);
    QCOMPARE(BackupCoordinator::preferredResumeTarget(QStringLiteral("idle"), QStringLiteral("comment"), false, 5, 1),
             BackupCoordinator::ResumeTarget::Comment);
    QCOMPARE(BackupCoordinator::resumeSummary(3, 2), QStringLiteral("resume pending | article=3 comment=2"));
    QCOMPARE(BackupCoordinator::seedResumeSummary(4, 9), QStringLiteral("resume seed analyze | next=4 last=9"));

    QList<JobStatusCountRecord> counts;
    counts.append(JobStatusCountRecord{QStringLiteral("article"), QStringLiteral("done"), 2});
    counts.append(JobStatusCountRecord{QStringLiteral("article"), QStringLiteral("queued"), 2});
    counts.append(JobStatusCountRecord{QStringLiteral("comment"), QStringLiteral("queued"), 3});
    const BackupCoordinator::PhaseProgressResult articleProgress = BackupCoordinator::progressFromState(
        QStringLiteral("incremental_backup"), false, true, false, false, 0, -1, counts, 0, 0);
    QCOMPARE(articleProgress.phasePercent, 50);
    QCOMPARE(articleProgress.overallPercent, 28);

    const BackupCoordinator::PhaseProgressResult seedProgress = BackupCoordinator::progressFromState(
        QStringLiteral("resume_seed_analyze"), true, false, false, true, 4, 9, {}, 0, 0);
    QCOMPARE(seedProgress.phasePercent, 40);
    QCOMPARE(seedProgress.overallPercent, 40);

    QList<JobStatusCountRecord> resumeCommentCounts;
    resumeCommentCounts.append(JobStatusCountRecord{QStringLiteral("comment"), QStringLiteral("done"), 2});
    resumeCommentCounts.append(JobStatusCountRecord{QStringLiteral("comment"), QStringLiteral("queued"), 2});
    const BackupCoordinator::PhaseProgressResult resumeCommentProgress = BackupCoordinator::progressFromState(
        QStringLiteral("resume_comment_backup"), false, false, true, false, 0, -1, resumeCommentCounts, 0, 0);
    QCOMPARE(resumeCommentProgress.phasePercent, 50);

    const BackupCoordinator::CompletionResult phaseFailure = BackupCoordinator::phaseCompletion(
        false, QStringLiteral("session recovery required: login"));
    QCOMPARE(phaseFailure.stopReason, QStringLiteral("session_recovery"));
    QCOMPARE(phaseFailure.speedText, QStringLiteral("재인증 필요"));
    QVERIFY(phaseFailure.logAsError);
    QVERIFY(phaseFailure.switchToLogin);

    const BackupCoordinator::CompletionResult userStop = BackupCoordinator::userStop(QStringLiteral("stop summary"));
    QCOMPARE(userStop.stopReason, QStringLiteral("user_stop"));
    QCOMPARE(userStop.etaText, QStringLiteral("stopped"));
    QCOMPARE(userStop.logLine, QStringLiteral("stop summary"));

    const BackupCoordinator::PhaseSetupResult phaseStart = BackupCoordinator::phaseStart(
        QStringLiteral("incremental_backup"), QStringLiteral("start summary"),
        QStringLiteral("park"), QStringLiteral("https://example.com"));
    QCOMPARE(phaseStart.phaseName, QStringLiteral("incremental_backup"));
    QCOMPARE(phaseStart.currentEntity, QStringLiteral("park"));
    QCOMPARE(phaseStart.speedText, QStringLiteral("대기 중"));

    const BackupCoordinator::PhaseSetupResult transition = BackupCoordinator::commentTransition(QStringLiteral("article ok"));
    QCOMPARE(transition.phaseName, QStringLiteral("comment_backup"));
    QCOMPARE(transition.currentEntity, QStringLiteral("comment"));
    QCOMPARE(transition.speedText, QStringLiteral("comment phase starting"));
    QVERIFY(transition.resumeSummary.contains(QStringLiteral("comment thread 단계로 전환")));

    QCOMPARE(BackupCoordinator::readOnlySummary(QStringLiteral("future schema")),
             QStringLiteral("storage is read-only: future schema"));
    QCOMPARE(BackupCoordinator::verificationBlockedSummary(QStringList{QStringLiteral("missing manifest"), QStringLiteral("db mismatch")}),
             QStringLiteral("백업 재개 불가: missing manifest, db mismatch"));
    QCOMPARE(BackupCoordinator::stopRequestSummary(),
             QStringLiteral("사용자 중단 요청: 현재 요청 이후 안전하게 정지"));
    QCOMPARE(BackupCoordinator::stopRequestedStatusMessage(),
             QStringLiteral("중단 요청을 전달했습니다. 현재 요청을 정리한 뒤 멈춥니다."));
    QCOMPARE(BackupCoordinator::noRunningOperationMessage(),
             QStringLiteral("중단할 실행 중 작업이 없습니다."));
    QCOMPARE(BackupCoordinator::busyWarningText(QStringLiteral("백업 검증을")),
             QStringLiteral("백업 실행 중에는 백업 검증을 수행할 수 없습니다.\n먼저 중단 후 정지 완료 상태에서 다시 시도해 주세요."));
    QCOMPARE(BackupCoordinator::resetFailureText(QStringLiteral("db broken")),
             QStringLiteral("로컬 백업 데이터를 초기화하지 못했습니다.\ndb broken"));

    BackupVerificationReport report;
    report.boardCd = QStringLiteral("park");
    report.warningCount = 1;
    report.reportPath = QStringLiteral("/tmp/verification_report.json");
    report.recommendedResumeTarget = QStringLiteral("article");
    report.articleSeedCount = 2;
    report.articleRevisionCount = 1;
    report.commentRevisionCount = 0;
    QVERIFY(BackupCoordinator::verificationHeadline(report).contains(QStringLiteral("경고")));
    QCOMPARE(BackupCoordinator::verificationDialogSeverity(report), BackupCoordinator::VerificationDialogSeverity::Information);
    QVERIFY(BackupCoordinator::verificationSummaryText(report).contains(QStringLiteral("resume target=article")));
    QCOMPARE(BackupCoordinator::verificationReportPathText(report.reportPath),
             QStringLiteral("검증 리포트: /tmp/verification_report.json"));
    QVERIFY(BackupCoordinator::verificationDialogText(report).contains(QStringLiteral("검증 리포트: /tmp/verification_report.json")));
    QVERIFY(BackupCoordinator::verificationLogSummary(report).contains(QStringLiteral("warnings=1")));
    report.issues.append(BackupVerificationIssue{QStringLiteral("warning"), QStringLiteral("asset"), QStringLiteral("article:1"), QStringLiteral("missing asset")});
    QCOMPARE(BackupCoordinator::verificationIssueLogLine(report.issues.first()),
             QStringLiteral("[warning] asset article:1 - missing asset"));
    const QStringList details = BackupCoordinator::verificationDetailLines(report, 1);
    QCOMPARE(details.size(), 1);
    QVERIFY(details.first().contains(QStringLiteral("missing asset")));
}

void CoreHelperTests::classifyResponses()
{
    const ResponseClassification emptyFragment = ResponseClassifier::classify(
        QStringLiteral("https://www.clien.net/service/board/park/19100001/comment?order=date&po=1&ps=200"),
        200, QStringLiteral(" \n"));
    QCOMPARE(static_cast<int>(emptyFragment.responseClass), static_cast<int>(ResponseClass::EmptyFragment));
    QCOMPARE(emptyFragment.reasonCode, QStringLiteral("empty_comment_fragment"));

    const ResponseClassification forbidden = ResponseClassifier::classify(
        QStringLiteral("https://www.clien.net/service/board/delete/view/park/19100002"),
        400,
        QStringLiteral("<body class=\"error\"><div class=\"content_serviceError\"><h2 class=\"error_title\">접근이 금지되었습니다.</h2><p class=\"error_info\">삭제된 글</p></div></body>"));
    QCOMPARE(static_cast<int>(forbidden.responseClass), static_cast<int>(ResponseClass::ForbiddenErrorPage));
    QVERIFY(forbidden.tombstoneCandidate);
    QCOMPARE(forbidden.reasonCode, QStringLiteral("delete_view_forbidden"));

    const ResponseClassification forbiddenWithEmailText = ResponseClassifier::classify(
        QStringLiteral("https://www.clien.net/service/board/delete/view/park/17835386"),
        400,
        QStringLiteral("<body class=\"error\"><div class=\"content_serviceError\"><h2 class=\"error_title\">접근이 금지되었습니다.</h2><p class=\"error_info\">삭제된 글</p></div><div class=\"modal\">이메일 인증 후 이용 가능합니다.</div></body>"));
    QCOMPARE(static_cast<int>(forbiddenWithEmailText.responseClass), static_cast<int>(ResponseClass::ForbiddenErrorPage));
    QCOMPARE(forbiddenWithEmailText.reasonCode, QStringLiteral("delete_view_forbidden"));

    const ResponseClassification serviceError = ResponseClassifier::classify(
        QStringLiteral("https://www.clien.net/service/board/neighbor/park/19100002/prev"),
        404,
        QStringLiteral("<body class=\"error\"><div class=\"content_serviceError\"><h2 class=\"error_title\">서비스 에러가 발생했습니다.</h2></div></body>"));
    QCOMPARE(static_cast<int>(serviceError.responseClass), static_cast<int>(ResponseClass::ServiceErrorPage));
    QCOMPARE(serviceError.reasonCode, QStringLiteral("service_error_page"));

    const ResponseClassification loginPage = ResponseClassifier::classify(
        QStringLiteral("https://www.clien.net/service/auth/login"),
        200, QStringLiteral("<html><form id=\"loginForm\"></form></html>"));
    QCOMPARE(static_cast<int>(loginPage.responseClass), static_cast<int>(ResponseClass::LoginPage));
    QCOMPARE(loginPage.reasonCode, QStringLiteral("login_required"));

    const ResponseClassification emailVerification = ResponseClassifier::classify(
        QStringLiteral("https://www.clien.net/service/mypage/myInfo"),
        200, QStringLiteral("<html><div class=\"modal\">이메일 인증 후 이용 가능합니다.</div></html>"));
    QCOMPARE(static_cast<int>(emailVerification.responseClass), static_cast<int>(ResponseClass::EmailVerificationRequiredPage));
    QCOMPARE(emailVerification.reasonCode, QStringLiteral("email_verification_required"));

    const ResponseClassification articleWithEmbeddedLoginUi = ResponseClassifier::classify(
        QStringLiteral("https://www.clien.net/service/board/park/6990067"),
        200,
        QStringLiteral("<html><div class=\"post_view\"><div class=\"post_content\"><div class=\"post_article\">본문</div></div></div><form id=\"loginForm\"></form><div class=\"modal\">이메일 인증 후 이용 가능합니다.</div><input id=\"subject\" value=\"제목\"><input id=\"content\" value=\"내용\"></html>"));
    QCOMPARE(static_cast<int>(articleWithEmbeddedLoginUi.responseClass), static_cast<int>(ResponseClass::NormalHtml));
    QCOMPARE(articleWithEmbeddedLoginUi.reasonCode, QStringLiteral("normal_article_html"));

    const ResponseClassification otpRequired = ResponseClassifier::classify(
        QStringLiteral("https://www.clien.net/service/auth/login"),
        200, QStringLiteral("<html><section class=\"otp\">2단계 인증 OTP 입력</section></html>"));
    QCOMPARE(static_cast<int>(otpRequired.responseClass), static_cast<int>(ResponseClass::OtpRequiredPage));
    QCOMPARE(otpRequired.reasonCode, QStringLiteral("otp_required"));

    const ResponseClassification captchaRequired = ResponseClassifier::classify(
        QStringLiteral("https://www.clien.net/service/auth/login"),
        200, QStringLiteral("<html><script src=\"/assets/altcha.min.js\"></script><form id=\"loginForm\"></form></html>"));
    QCOMPARE(static_cast<int>(captchaRequired.responseClass), static_cast<int>(ResponseClass::CaptchaRequiredPage));
    QCOMPARE(captchaRequired.reasonCode, QStringLiteral("captcha_required"));
}

void CoreHelperTests::failureReasonPolicy()
{
    QCOMPARE(FailureReasonPolicy::normalizeReasonCode(QStringLiteral(" failed_comment_thread_job:missing_comment_json ")),
             QStringLiteral("missing_comment_json"));

    const QString payload = QStringLiteral(R"({"last_failure_reason":"failed_comment_thread_job:missing_comment_html"})");
    QCOMPARE(FailureReasonPolicy::extractReasonCodeFromPayload(payload),
             QStringLiteral("missing_comment_html"));

    QVERIFY(FailureReasonPolicy::isCommentRepairableReason(QStringLiteral("missing_comment_json")));
    QVERIFY(!FailureReasonPolicy::isCommentRepairableReason(QStringLiteral("comment_thread_fetch_failed")));
    QVERIFY(FailureReasonPolicy::isCommentRepairableReason(QStringLiteral("comment_thread_fetch_failed"), true));

    QVERIFY(FailureReasonPolicy::isCommentExcludedFromManualRetry(QStringLiteral("empty_comment_fragment_abnormal")));
    QVERIFY(!FailureReasonPolicy::isCommentExcludedFromManualRetry(QStringLiteral("missing_comment_json")));

    QVERIFY(FailureReasonPolicy::isCommentManualRetryAllowed(QStringLiteral("missing_comment_json")));
    QVERIFY(FailureReasonPolicy::isCommentManualRetryAllowed(QStringLiteral("empty_comment_fragment_abnormal")));
    QVERIFY(FailureReasonPolicy::isCommentManualRetryAllowed(QStringLiteral("comment_parser_mismatch")));
    QVERIFY(!FailureReasonPolicy::isCommentManualRetryAllowed(QString()));
    QVERIFY(FailureReasonPolicy::isCommentManualRetryAllowed(QString(), true));
}

QTEST_APPLESS_MAIN(CoreHelperTests)

#include "CoreHelperTests.moc"
