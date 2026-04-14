#include "backup/CommentBackupWorker.h"

#include "core/ResponseClassifier.h"
#include "core/StorageManager.h"
#include "core/WebSessionManager.h"
#include "parser/comment/2026_04_13/CommentFragmentParser.h"
#include "parser/article/2026_04_13/ArticleDetailParser.h"

#include <functional>
#include <QEventLoop>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QTimer>

namespace {
bool isSessionRecoveryClass(ResponseClass responseClass)
{
    return responseClass == ResponseClass::LoginPage
           || responseClass == ResponseClass::EmailVerificationRequiredPage
           || responseClass == ResponseClass::OtpRequiredPage
           || responseClass == ResponseClass::CaptchaRequiredPage;
}

QString sessionRecoveryMessage(ResponseClass responseClass)
{
    switch (responseClass) {
    case ResponseClass::EmailVerificationRequiredPage:
        return QStringLiteral("comment fetch requires email verification");
    case ResponseClass::OtpRequiredPage:
        return QStringLiteral("comment fetch requires OTP");
    case ResponseClass::CaptchaRequiredPage:
        return QStringLiteral("comment fetch requires captcha/altcha");
    case ResponseClass::LoginPage:
    default:
        return QStringLiteral("comment fetch redirected to login");
    }
}

QString commentTombstoneReason(const ResponseClassification &classification, bool fromMissingHref)
{
    if (classification.reasonCode == QStringLiteral("empty_comment_fragment")) {
        return fromMissingHref
            ? QStringLiteral("empty_comment_fragment: missing_href 또는 tombstone seed 와 결합된 빈 댓글 fragment")
            : QStringLiteral("empty_comment_fragment");
    }
    if (classification.reasonCode == QStringLiteral("delete_view_forbidden")) {
        return QStringLiteral("delete_view_forbidden: 삭제 보기 경로와 연관된 접근 금지");
    }
    if (classification.reasonCode == QStringLiteral("deleted_or_forbidden")) {
        return QStringLiteral("deleted_or_forbidden: 삭제되었거나 접근 금지된 댓글");
    }
    if (!classification.errorTitle.isEmpty() && !classification.errorInfo.isEmpty()) {
        return QStringLiteral("%1 | %2").arg(classification.errorTitle, classification.errorInfo);
    }
    if (!classification.errorTitle.isEmpty()) {
        return classification.errorTitle;
    }
    if (!classification.reasonCode.isEmpty()) {
        return classification.reasonCode;
    }
    return QStringLiteral("접근이 금지된 댓글 또는 삭제된 댓글");
}

bool isKnownZeroCommentThread(const BrowseRecord &row)
{
    return row.commentCountExpected == 0;
}

QString commentFailurePayload(const BrowseRecord &row,
                             const QString &reasonCode,
                             const QString &message)
{
    QJsonObject payload;
    payload.insert(QStringLiteral("board_cd"), row.boardCd);
    payload.insert(QStringLiteral("article_sn"), row.articleSn);
    payload.insert(QStringLiteral("source_url"), row.sourceUrl);
    payload.insert(QStringLiteral("canonical_url"), row.canonicalUrl);
    payload.insert(QStringLiteral("timestamp_text"), row.timestampText);
    payload.insert(QStringLiteral("last_failure_reason"), reasonCode);
    payload.insert(QStringLiteral("last_failure_message"), message);
    payload.insert(QStringLiteral("last_failure_at"), QDateTime::currentDateTime().toString(Qt::ISODateWithMs));
    return QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact));
}

void archiveCommentParseMismatchFixture(StorageManager *storageManager,
                                       const QString &url,
                                       const QString &html,
                                       const BrowseRecord &row,
                                       int expectedCount,
                                       const QString &noteSuffix = QString())
{
    if (storageManager == nullptr || html.trimmed().isEmpty()) {
        return;
    }

    QString note = QStringLiteral("article_sn=%1 expected=%2").arg(row.articleSn).arg(expectedCount);
    if (!row.commentSn.isEmpty()) {
        note += QStringLiteral(" comment_sn=%1").arg(row.commentSn);
    }
    if (!noteSuffix.trimmed().isEmpty()) {
        note += QStringLiteral(" | %1").arg(noteSuffix.trimmed());
    }

    storageManager->archiveFixture(QStringLiteral("comment_fragment_parse_mismatch"),
                                   url,
                                   ResponseClass::NormalHtml,
                                   html,
                                   CommentFragmentParser::version(),
                                   note);
}

bool downloadBinaryWithRetry(QNetworkAccessManager *network,
                             const BackupSettings &settings,
                             int *requestCount,
                             const QString &url,
                             const QString &referer,
                             const QString &reasonPrefix,
                             const std::function<void(const QString &)> &logError,
                             const std::function<bool(int, int, bool, const QString &)> &waitFn,
                             const std::function<bool()> &shouldStop,
                             QPointer<QNetworkReply> *activeReply,
                             QByteArray *bytes,
                             QByteArray *contentType)
{
    if (bytes == nullptr || contentType == nullptr || url.isEmpty()) {
        return false;
    }

    for (int attempt = 0; attempt <= settings.maxRetry; ++attempt) {
        if (!waitFn(settings.imageDelayMinSec, settings.imageDelayMaxSec, false, reasonPrefix)) {
            return false;
        }

        QNetworkRequest request{QUrl(url)};
        request.setHeader(QNetworkRequest::UserAgentHeader,
                          QStringLiteral("Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome Safari/537.36"));
        request.setRawHeader("Accept", "*/*");
        request.setRawHeader("Referer", referer.toUtf8());
        request.setTransferTimeout(qMax(5, settings.requestTimeoutSec) * 1000);

        ++(*requestCount);
        QNetworkReply *reply = network->get(request);
        if (activeReply != nullptr) {
            *activeReply = reply;
        }
        QEventLoop loop;
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();
        if (activeReply != nullptr) {
            *activeReply = nullptr;
        }

        const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (shouldStop() && reply->error() == QNetworkReply::OperationCanceledError) {
            reply->deleteLater();
            return false;
        }
        if (reply->error() == QNetworkReply::NoError && statusCode >= 200 && statusCode < 300) {
            *bytes = reply->readAll();
            *contentType = reply->header(QNetworkRequest::ContentTypeHeader).toByteArray();
            reply->deleteLater();
            return true;
        }

        logError(QStringLiteral("%1 failed: url=%2 http=%3 error=%4")
                     .arg(reasonPrefix, url)
                     .arg(statusCode)
                     .arg(reply->errorString()));
        reply->deleteLater();
        if (shouldStop()) {
            return false;
        }
        if (attempt < settings.maxRetry && (statusCode == 0 || statusCode == 429 || statusCode >= 500)) {
            if (!waitFn(settings.retryWaitDefaultSec, settings.retryWaitDefaultSec, false,
                        QStringLiteral("%1 retry").arg(reasonPrefix))) {
                return false;
            }
            continue;
        }
        break;
    }

    return false;
}
}

CommentBackupWorker::CommentBackupWorker(StorageManager *storageManager,
                                         WebSessionManager *sessionManager,
                                         QObject *parent)
    : QObject(parent)
    , m_storageManager(storageManager)
    , m_sessionManager(sessionManager)
    , m_network(new QNetworkAccessManager(this))
    , m_cookieJar(new QNetworkCookieJar(this))
{
    m_network->setCookieJar(m_cookieJar);
}

bool CommentBackupWorker::isBusy() const
{
    return m_busy;
}

void CommentBackupWorker::requestStop()
{
    if (!m_busy || m_stopRequested) {
        return;
    }

    m_stopRequested = true;
    emit logMessage(QStringLiteral("comment backup stop requested"));
    if (m_activeReply != nullptr) {
        m_activeReply->abort();
    }
}

void CommentBackupWorker::finishStopped(const QString &summary, const BrowseRecord *currentRow)
{
    if (currentRow != nullptr && !currentRow->recordKey.isEmpty()) {
        m_storageManager->setJobStatus(QStringLiteral("comment"), currentRow->recordKey, QStringLiteral("queued"));
    }
    m_busy = false;
    m_activeReply = nullptr;
    emit busyStateChanged(false);
    emit stopped(summary);
}

void CommentBackupWorker::applySettings(const BackupSettings &settings)
{
    m_settings = settings;
}

void CommentBackupWorker::startFullBackup()
{
    start(false);
}

void CommentBackupWorker::startIncrementalBackup()
{
    start(true);
}

void CommentBackupWorker::startFailedRetryBackup(const QStringList &recordKeys)
{
    start(false, recordKeys);
}

void CommentBackupWorker::start(bool onlyPending, const QStringList &recordKeys)
{
    if (m_busy) {
        emit errorMessage(QStringLiteral("comment backup worker is busy"));
        return;
    }

    if (m_sessionManager->cookieCount() <= 0) {
        emit errorMessage(QStringLiteral("쿠키가 없습니다. comment 백업 전에 로그인 세션을 확보하세요."));
        emit finished(false, QStringLiteral("쿠키 없음"));
        return;
    }

    if (!recordKeys.isEmpty()) {
        m_queue = m_storageManager->commentFailedRetryRecords(recordKeys);
    } else {
        m_queue = m_storageManager->commentSourceArticleRecords(onlyPending);
    }
    m_index = 0;
    m_storedCount = 0;
    m_requestCount = 0;
    m_retryCounts.clear();
    m_busy = true;
    m_stopRequested = false;
    m_activeReply = nullptr;
    emit busyStateChanged(true);
    syncCookies();

    if (m_queue.isEmpty()) {
        m_busy = false;
        emit busyStateChanged(false);
        emit finished(true, QStringLiteral("백업할 comment seed 가 없습니다."));
        return;
    }

    emit logMessage(QStringLiteral("comment thread backup start: articles=%1 mode=%2")
                        .arg(m_queue.size())
                        .arg(!recordKeys.isEmpty()
                                 ? QStringLiteral("failed_retry")
                                 : (onlyPending ? QStringLiteral("incremental") : QStringLiteral("full"))));
    fetchNext();
}

void CommentBackupWorker::syncCookies()
{
    m_cookieJar->deleteLater();
    m_cookieJar = new QNetworkCookieJar(this);
    m_network->setCookieJar(m_cookieJar);

    const QList<QNetworkCookie> cookies = m_sessionManager->cookies();
    for (const QNetworkCookie &cookie : cookies) {
        m_cookieJar->insertCookie(cookie);
    }
}

void CommentBackupWorker::fetchNext()
{
    if (m_stopRequested) {
        finishStopped(QStringLiteral("comment backup 중단됨: stored=%1 pending=%2")
                          .arg(m_storedCount)
                          .arg(qMax(0, m_queue.size() - m_index)));
        return;
    }
    if (m_index >= m_queue.size()) {
        m_busy = false;
        emit busyStateChanged(false);
        emit finished(true, QStringLiteral("comment backup complete: stored=%1").arg(m_storedCount));
        return;
    }

    const BrowseRecord row = m_queue.at(m_index);
    if (row.articleSn.isEmpty() || row.boardCd.isEmpty()) {
        emit errorMessage(QStringLiteral("skip comment thread without article ids: %1").arg(row.recordKey));
        m_storageManager->setJobStatus(QStringLiteral("comment"), row.recordKey, QStringLiteral("skipped"));
        ++m_index;
        fetchNext();
        return;
    }

    if (!waitForDelay(m_settings.pageDelayMinSec, m_settings.pageDelayMaxSec, true,
                      QStringLiteral("comment thread article %1").arg(row.articleSn))) {
        finishStopped(QStringLiteral("comment backup 중단됨: stored=%1 pending=%2")
                          .arg(m_storedCount)
                          .arg(qMax(0, m_queue.size() - m_index)),
                      &row);
        return;
    }
    m_storageManager->setJobStatus(QStringLiteral("comment"), row.recordKey, QStringLiteral("running"));

    QNetworkRequest request{QUrl(fragmentUrl(row))};
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome Safari/537.36"));
    request.setRawHeader("Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8");
    request.setRawHeader("Referer", row.canonicalUrl.toUtf8());
    request.setTransferTimeout(qMax(5, m_settings.requestTimeoutSec) * 1000);

    ++m_requestCount;
    emit logMessage(QStringLiteral("comment thread GET %1").arg(request.url().toString()));
    QNetworkReply *reply = m_network->get(request);
    m_activeReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        handleReply(reply);
    });
}

void CommentBackupWorker::handleReply(QNetworkReply *reply)
{
    const BrowseRecord row = m_queue.at(m_index);
    m_activeReply = nullptr;
    const QString requestKey = QStringLiteral("comment_thread:%1").arg(row.articleSn);
    const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString html = QString::fromUtf8(reply->readAll());
    const QString url = fragmentUrl(row);
    const ResponseClassification classification = ResponseClassifier::classify(url, statusCode, html);
    if (m_storageManager != nullptr
        && (m_settings.saveRawHtml
            || classification.responseClass != ResponseClass::NormalHtml)) {
        m_storageManager->archiveFixture(QStringLiteral("comment_fragment"),
                                         url,
                                         classification.responseClass,
                                         html,
                                         CommentFragmentParser::version(),
                                         QStringLiteral("article_sn=%1 comment_sn=%2").arg(row.articleSn, row.commentSn));
    }

    if (m_stopRequested && reply->error() == QNetworkReply::OperationCanceledError) {
        reply->deleteLater();
        finishStopped(QStringLiteral("comment backup 중단됨: stored=%1 pending=%2")
                          .arg(m_storedCount)
                          .arg(qMax(0, m_queue.size() - m_index)),
                      &row);
        return;
    }

    if (isSessionRecoveryClass(classification.responseClass)) {
        const QString summary = QStringLiteral("session recovery required: %1 | article=%2")
                                    .arg(sessionRecoveryMessage(classification.responseClass), row.articleSn);
        emit errorMessage(summary);
        m_storageManager->setJobStatus(QStringLiteral("comment"), row.recordKey, QStringLiteral("retry_wait"));
        m_busy = false;
        m_activeReply = nullptr;
        emit busyStateChanged(false);
        reply->deleteLater();
        emit finished(false, summary);
        return;
    }

    if (classification.responseClass == ResponseClass::ForbiddenErrorPage && (row.tombstone || row.missingHref || classification.tombstoneCandidate)) {
        m_storageManager->setJobStatus(QStringLiteral("comment"), row.recordKey, QStringLiteral("tombstone"));
        emit logMessage(QStringLiteral("comment thread tombstone classified: article=%1 title=%2")
                            .arg(row.articleSn, classification.errorTitle));
        reply->deleteLater();
        ++m_index;
        fetchNext();
        return;
    }

    if (classification.responseClass == ResponseClass::EmptyFragment) {
        if (row.tombstone || row.missingHref) {
            m_storageManager->setJobStatus(QStringLiteral("comment"), row.recordKey, QStringLiteral("tombstone"));
            emit logMessage(QStringLiteral("comment thread tombstone classified from empty fragment: article=%1").arg(row.articleSn));
            reply->deleteLater();
            ++m_index;
            fetchNext();
            return;
        }

        if (isKnownZeroCommentThread(row)) {
            m_storageManager->setJobStatus(QStringLiteral("comment"), row.recordKey, QStringLiteral("done"));
            emit logMessage(QStringLiteral("zero_comment_thread_confirmed: article=%1").arg(row.articleSn));
            reply->deleteLater();
            ++m_index;
            fetchNext();
            return;
        }

        if (row.commentCountExpected < 0) {
            int probeExpectedCount = -1;
            ResponseClassification probeClassification;
            QString probeErrorText;
            const bool probeAttempted = probeExpectedCommentCount(row,
                                                                  &probeExpectedCount,
                                                                  &probeClassification,
                                                                  &probeErrorText);

            if (m_stopRequested) {
                reply->deleteLater();
                finishStopped(QStringLiteral("comment backup 중단됨: stored=%1 pending=%2")
                                  .arg(m_storedCount)
                                  .arg(qMax(0, m_queue.size() - m_index)),
                              &row);
                return;
            }

            if (probeAttempted && isSessionRecoveryClass(probeClassification.responseClass)) {
                const QString summary = QStringLiteral("session recovery required: %1 | article=%2")
                                            .arg(sessionRecoveryMessage(probeClassification.responseClass), row.articleSn);
                emit errorMessage(summary);
                m_storageManager->setJobStatus(QStringLiteral("comment"), row.recordKey, QStringLiteral("retry_wait"));
                m_busy = false;
                m_activeReply = nullptr;
                emit busyStateChanged(false);
                reply->deleteLater();
                emit finished(false, summary);
                return;
            }

            if (probeAttempted
                && probeClassification.responseClass == ResponseClass::ForbiddenErrorPage
                && probeClassification.tombstoneCandidate) {
                m_storageManager->setJobStatus(QStringLiteral("comment"), row.recordKey, QStringLiteral("tombstone"));
                emit logMessage(QStringLiteral("comment thread tombstone classified from detail probe: article=%1")
                                    .arg(row.articleSn));
                reply->deleteLater();
                ++m_index;
                fetchNext();
                return;
            }

            if (probeAttempted && probeExpectedCount == 0) {
                m_storageManager->setJobStatus(QStringLiteral("comment"), row.recordKey, QStringLiteral("done"));
                emit logMessage(QStringLiteral("zero_comment_thread_confirmed: article=%1 (detail probe)").arg(row.articleSn));
                reply->deleteLater();
                ++m_index;
                fetchNext();
                return;
            }

            if (probeAttempted && probeExpectedCount > 0) {
                const QString reasonCode = QStringLiteral("empty_comment_fragment_abnormal_expected_positive");
                const QString message = QStringLiteral("comment fragment empty but expected=%1: article=%2")
                                            .arg(probeExpectedCount)
                                            .arg(row.articleSn);
                emit errorMessage(message);
                m_storageManager->setJobStatus(QStringLiteral("comment"),
                                               row.recordKey,
                                               QStringLiteral("failed"),
                                               commentFailurePayload(row, reasonCode, message));
                reply->deleteLater();
                ++m_index;
                fetchNext();
                return;
            }

            if (probeAttempted && !probeErrorText.trimmed().isEmpty()) {
                emit logMessage(QStringLiteral("comment empty probe unresolved: article=%1 detail=%2")
                                    .arg(row.articleSn, probeErrorText));
            }
        }

        const QString reasonCode = QStringLiteral("empty_comment_fragment_abnormal");
        const QString message = QStringLiteral("comment fragment empty: article=%1").arg(row.articleSn);
        emit errorMessage(message);
        m_storageManager->setJobStatus(QStringLiteral("comment"),
                                       row.recordKey,
                                       QStringLiteral("failed"),
                                       commentFailurePayload(row, reasonCode, message));
        reply->deleteLater();
        ++m_index;
        fetchNext();
        return;
    }

    if (reply->error() != QNetworkReply::NoError || statusCode < 200 || statusCode >= 300) {
        if (m_stopRequested) {
            reply->deleteLater();
            finishStopped(QStringLiteral("comment backup 중단됨: stored=%1 pending=%2")
                              .arg(m_storedCount)
                              .arg(qMax(0, m_queue.size() - m_index)),
                          &row);
            return;
        }
        emit errorMessage(QStringLiteral("comment thread fetch failed: article=%1 http=%2 error=%3")
                              .arg(row.articleSn)
                              .arg(statusCode)
                              .arg(reply->errorString()));
        reply->deleteLater();
        if (shouldRetry(requestKey, statusCode, QStringLiteral("comment thread fetch failed: article=%1 http=%2").arg(row.articleSn).arg(statusCode))) {
            m_storageManager->setJobStatus(QStringLiteral("comment"), row.recordKey, QStringLiteral("retry_wait"));
            fetchNext();
            return;
        }
        const QString message = QStringLiteral("comment thread fetch failed: article=%1 http=%2 error=%3")
                                    .arg(row.articleSn)
                                    .arg(statusCode)
                                    .arg(reply->errorString());
        m_storageManager->setJobStatus(QStringLiteral("comment"),
                                       row.recordKey,
                                       QStringLiteral("failed"),
                                       commentFailurePayload(row, QStringLiteral("comment_thread_fetch_failed"), message));
        ++m_index;
        fetchNext();
        return;
    }

    const QList<CommentDetailRecord> comments = CommentFragmentParser::parse(row.boardCd, row.articleSn, row.canonicalUrl, html);
    if (comments.isEmpty()) {
        if (isKnownZeroCommentThread(row)) {
            m_storageManager->setJobStatus(QStringLiteral("comment"), row.recordKey, QStringLiteral("done"));
            emit logMessage(QStringLiteral("zero_comment_thread_confirmed: article=%1 parsed=0").arg(row.articleSn));
            reply->deleteLater();
            ++m_index;
            fetchNext();
            return;
        }

        int expectedCount = row.commentCountExpected;
        bool probeAttempted = false;
        ResponseClassification probeClassification;
        QString probeErrorText;
        if (expectedCount < 0) {
            probeAttempted = probeExpectedCommentCount(row,
                                                       &expectedCount,
                                                       &probeClassification,
                                                       &probeErrorText);

            if (m_stopRequested) {
                reply->deleteLater();
                finishStopped(QStringLiteral("comment backup 중단됨: stored=%1 pending=%2")
                                  .arg(m_storedCount)
                                  .arg(qMax(0, m_queue.size() - m_index)),
                              &row);
                return;
            }

            if (probeAttempted && isSessionRecoveryClass(probeClassification.responseClass)) {
                const QString summary = QStringLiteral("session recovery required: %1 | article=%2")
                                            .arg(sessionRecoveryMessage(probeClassification.responseClass), row.articleSn);
                emit errorMessage(summary);
                m_storageManager->setJobStatus(QStringLiteral("comment"), row.recordKey, QStringLiteral("retry_wait"));
                m_busy = false;
                m_activeReply = nullptr;
                emit busyStateChanged(false);
                reply->deleteLater();
                emit finished(false, summary);
                return;
            }

            if (probeAttempted
                && probeClassification.responseClass == ResponseClass::ForbiddenErrorPage
                && probeClassification.tombstoneCandidate) {
                m_storageManager->setJobStatus(QStringLiteral("comment"), row.recordKey, QStringLiteral("tombstone"));
                emit logMessage(QStringLiteral("comment thread tombstone classified from parse-mismatch detail probe: article=%1")
                                    .arg(row.articleSn));
                reply->deleteLater();
                ++m_index;
                fetchNext();
                return;
            }

            if (probeAttempted && expectedCount == 0) {
                m_storageManager->setJobStatus(QStringLiteral("comment"), row.recordKey, QStringLiteral("done"));
                emit logMessage(QStringLiteral("zero_comment_thread_confirmed: article=%1 (detail probe after parse mismatch)").arg(row.articleSn));
                reply->deleteLater();
                ++m_index;
                fetchNext();
                return;
            }

            if (probeAttempted && !probeErrorText.trimmed().isEmpty()) {
                emit logMessage(QStringLiteral("comment parse mismatch probe unresolved: article=%1 detail=%2")
                                    .arg(row.articleSn, probeErrorText));
            }
        }

        QString message;
        if (expectedCount > 0) {
            message = QStringLiteral("comment thread parsed with no rows but expected=%1: article=%2")
                          .arg(expectedCount)
                          .arg(row.articleSn);
        } else if (probeAttempted && !probeErrorText.trimmed().isEmpty()) {
            message = QStringLiteral("comment thread parsed with no rows: article=%1 detail=%2")
                          .arg(row.articleSn, probeErrorText);
        } else {
            message = QStringLiteral("comment thread parsed with no rows: article=%1").arg(row.articleSn);
        }

        archiveCommentParseMismatchFixture(m_storageManager,
                                           url,
                                           html,
                                           row,
                                           expectedCount,
                                           probeErrorText);
        emit errorMessage(message);
        m_storageManager->setJobStatus(QStringLiteral("comment"),
                                       row.recordKey,
                                       QStringLiteral("failed"),
                                       commentFailurePayload(row, QStringLiteral("comment_parser_mismatch"), message));
        reply->deleteLater();
        ++m_index;
        fetchNext();
        return;
    }

    int storedInThread = 0;
    for (CommentDetailRecord target : comments) {
        if (m_stopRequested) {
            reply->deleteLater();
            finishStopped(QStringLiteral("comment backup 중단됨: stored=%1 pending=%2")
                              .arg(m_storedCount)
                              .arg(qMax(0, m_queue.size() - m_index)),
                          &row);
            return;
        }
        const int plannedRevisionNo = m_storageManager->nextCommentRevisionNo(target.commentSn);
        if (!downloadImages(row, &target, plannedRevisionNo)) {
            if (!m_stopRequested) {
                emit errorMessage(QStringLiteral("comment image download partial/failed: comment=%1").arg(target.commentSn));
            }
        }
        if (!downloadMedia(row, &target, plannedRevisionNo)) {
            if (!m_stopRequested) {
                emit errorMessage(QStringLiteral("comment media download partial/failed: comment=%1").arg(target.commentSn));
            }
        }

        int revisionNo = 0;
        if (!m_storageManager->saveCommentRevision(target, &revisionNo)) {
            if (m_stopRequested) {
                reply->deleteLater();
                finishStopped(QStringLiteral("comment backup 중단됨: stored=%1 pending=%2")
                                  .arg(m_storedCount)
                                  .arg(qMax(0, m_queue.size() - m_index)),
                              &row);
                return;
            }
            const QString message = QStringLiteral("comment save failed: comment=%1").arg(target.commentSn);
            emit errorMessage(message);
            m_storageManager->setJobStatus(QStringLiteral("comment"),
                                           row.recordKey,
                                           QStringLiteral("failed"),
                                           commentFailurePayload(row, QStringLiteral("comment_save_failed"), message));
            reply->deleteLater();
            ++m_index;
            fetchNext();
            return;
        }

        ++m_storedCount;
        ++storedInThread;
        emit commentStored(target.commentSn, revisionNo);
        emit logMessage(QStringLiteral("comment stored: article=%1 comment=%2 revision=%3")
                            .arg(row.articleSn)
                            .arg(target.commentSn)
                            .arg(revisionNo));

        if (m_stopRequested) {
            reply->deleteLater();
            finishStopped(QStringLiteral("comment backup 중단됨: stored=%1 pending=%2")
                              .arg(m_storedCount)
                              .arg(qMax(0, m_queue.size() - m_index)),
                          &row);
            return;
        }
    }

    m_retryCounts.remove(requestKey);
    m_storageManager->setJobStatus(QStringLiteral("comment"), row.recordKey, QStringLiteral("done"));
    emit logMessage(QStringLiteral("comment thread stored: article=%1 comments=%2")
                        .arg(row.articleSn)
                        .arg(storedInThread));

    reply->deleteLater();
    ++m_index;
    if (m_stopRequested) {
        finishStopped(QStringLiteral("comment backup 중단됨: stored=%1 pending=%2")
                          .arg(m_storedCount)
                          .arg(qMax(0, m_queue.size() - m_index)));
        return;
    }
    fetchNext();
}

bool CommentBackupWorker::downloadImages(const BrowseRecord &row, CommentDetailRecord *detail, int plannedRevisionNo)
{
    if (detail == nullptr) {
        return false;
    }

    const QString imageDir = QStringLiteral("%1/comments/%2/rev_%3/images")
                                 .arg(m_storageManager->backupRoot(),
                                      detail->commentSn,
                                      QStringLiteral("%1").arg(plannedRevisionNo, 4, 10, QChar('0')));
    if (!QDir().mkpath(imageDir)) {
        return false;
    }

    bool allOk = true;
    for (int i = 0; i < detail->images.size(); ++i) {
        ArticleImageRecord &image = detail->images[i];
        const QString imageUrl = image.originalUrl.isEmpty() ? image.canonicalUrl : image.originalUrl;
        if (imageUrl.isEmpty()) {
            allOk = false;
            continue;
        }

        QByteArray bytes;
        QByteArray contentType;
        const bool imageOk = downloadBinaryWithRetry(
            m_network,
            m_settings,
            &m_requestCount,
            imageUrl,
            detail->canonicalUrl,
            QStringLiteral("comment image"),
            [this](const QString &message) { emit errorMessage(message); },
            [this](int minSec, int maxSec, bool batchAware, const QString &reason) {
                return waitForDelay(minSec, maxSec, batchAware, reason);
            },
            [this]() { return m_stopRequested; },
            &m_activeReply,
            &bytes,
            &contentType);

        if (!imageOk) {
            allOk = false;
            continue;
        }

        const QString extension = imageFileExtension(imageUrl, contentType);
        const QString fileName = QStringLiteral("%1%2").arg(i + 1, 3, 10, QChar('0')).arg(extension);
        const QString absolutePath = imageDir + QStringLiteral("/") + fileName;

        QFile file(absolutePath);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            emit errorMessage(QStringLiteral("comment image save failed: %1").arg(absolutePath));
            allOk = false;
            continue;
        }
        file.write(bytes);
        file.close();

        image.localFilePath = absolutePath;
        image.localRelativePath = QStringLiteral("images/%1").arg(fileName);
        image.contentType = QString::fromUtf8(contentType);
    }

    return allOk;
}

bool CommentBackupWorker::downloadMedia(const BrowseRecord &row, CommentDetailRecord *detail, int plannedRevisionNo)
{
    if (detail == nullptr) {
        return false;
    }

    const QString mediaDir = QStringLiteral("%1/comments/%2/rev_%3/media")
                                 .arg(m_storageManager->backupRoot(),
                                      detail->commentSn,
                                      QStringLiteral("%1").arg(plannedRevisionNo, 4, 10, QChar('0')));
    if (!QDir().mkpath(mediaDir)) {
        return false;
    }

    bool allOk = true;
    for (int i = 0; i < detail->media.size(); ++i) {
        CommentMediaRecord &media = detail->media[i];
        const QString mediaUrl = media.originalUrl.isEmpty() ? media.canonicalUrl : media.originalUrl;
        if (mediaUrl.isEmpty()) {
            allOk = false;
            continue;
        }

        QByteArray bytes;
        QByteArray contentType;
        const bool mediaOk = downloadBinaryWithRetry(
            m_network,
            m_settings,
            &m_requestCount,
            mediaUrl,
            detail->canonicalUrl,
            QStringLiteral("comment media"),
            [this](const QString &message) { emit errorMessage(message); },
            [this](int minSec, int maxSec, bool batchAware, const QString &reason) {
                return waitForDelay(minSec, maxSec, batchAware, reason);
            },
            [this]() { return m_stopRequested; },
            &m_activeReply,
            &bytes,
            &contentType);
        if (!mediaOk) {
            allOk = false;
        } else {
            const QString extension = mediaFileExtension(mediaUrl, contentType, media.mediaKind);
            const QString fileName = QStringLiteral("%1%2").arg(i + 1, 3, 10, QChar('0')).arg(extension);
            const QString absolutePath = mediaDir + QStringLiteral("/") + fileName;
            QFile file(absolutePath);
            if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                emit errorMessage(QStringLiteral("comment media save failed: %1").arg(absolutePath));
                allOk = false;
            } else {
                file.write(bytes);
                file.close();
                media.localFilePath = absolutePath;
                media.localRelativePath = QStringLiteral("media/%1").arg(fileName);
                media.contentType = QString::fromUtf8(contentType);
            }
        }

        if (!media.alternateUrl.isEmpty()) {
            QByteArray altBytes;
            QByteArray altContentType;
            const bool altOk = downloadBinaryWithRetry(
                m_network,
                m_settings,
                &m_requestCount,
                media.alternateUrl,
                detail->canonicalUrl,
                QStringLiteral("comment media alternate"),
                [this](const QString &message) { emit errorMessage(message); },
                [this](int minSec, int maxSec, bool batchAware, const QString &reason) {
                    return waitForDelay(minSec, maxSec, batchAware, reason);
                },
                [this]() { return m_stopRequested; },
                &m_activeReply,
                &altBytes,
                &altContentType);
            if (!altOk) {
                allOk = false;
            } else {
                const QString extension = mediaFileExtension(media.alternateUrl, altContentType, QStringLiteral("gif"));
                const QString fileName = QStringLiteral("%1_alt%2").arg(i + 1, 3, 10, QChar('0')).arg(extension);
                const QString absolutePath = mediaDir + QStringLiteral("/") + fileName;
                QFile file(absolutePath);
                if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    emit errorMessage(QStringLiteral("comment media alternate save failed: %1").arg(absolutePath));
                    allOk = false;
                } else {
                    file.write(altBytes);
                    file.close();
                    media.alternateLocalFilePath = absolutePath;
                    media.alternateLocalRelativePath = QStringLiteral("media/%1").arg(fileName);
                    media.alternateContentType = QString::fromUtf8(altContentType);
                }
            }
        }

        if (!media.posterUrl.isEmpty()) {
            QByteArray posterBytes;
            QByteArray posterContentType;
            const bool posterOk = downloadBinaryWithRetry(
                m_network,
                m_settings,
                &m_requestCount,
                media.posterUrl,
                detail->canonicalUrl,
                QStringLiteral("comment media poster"),
                [this](const QString &message) { emit errorMessage(message); },
                [this](int minSec, int maxSec, bool batchAware, const QString &reason) {
                    return waitForDelay(minSec, maxSec, batchAware, reason);
                },
                [this]() { return m_stopRequested; },
                &m_activeReply,
                &posterBytes,
                &posterContentType);
            if (!posterOk) {
                allOk = false;
            } else {
                const QString extension = imageFileExtension(media.posterUrl, posterContentType);
                const QString fileName = QStringLiteral("%1_poster%2").arg(i + 1, 3, 10, QChar('0')).arg(extension);
                const QString absolutePath = mediaDir + QStringLiteral("/") + fileName;
                QFile file(absolutePath);
                if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    emit errorMessage(QStringLiteral("comment media poster save failed: %1").arg(absolutePath));
                    allOk = false;
                } else {
                    file.write(posterBytes);
                    file.close();
                    media.posterLocalFilePath = absolutePath;
                    media.posterLocalRelativePath = QStringLiteral("media/%1").arg(fileName);
                    media.posterContentType = QString::fromUtf8(posterContentType);
                }
            }
        }
    }

    return allOk;
}

bool CommentBackupWorker::probeExpectedCommentCount(const BrowseRecord &row,
                                                    int *commentCountExpected,
                                                    ResponseClassification *classification,
                                                    QString *errorText)
{
    if (commentCountExpected != nullptr) {
        *commentCountExpected = -1;
    }
    if (classification != nullptr) {
        *classification = ResponseClassification();
    }
    if (errorText != nullptr) {
        errorText->clear();
    }

    const QString probeUrl = row.canonicalUrl.trimmed();
    if (probeUrl.isEmpty()) {
        if (errorText != nullptr) {
            *errorText = QStringLiteral("canonical_url missing");
        }
        return false;
    }

    QNetworkRequest request{QUrl(probeUrl)};
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome Safari/537.36"));
    request.setRawHeader("Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8");
    request.setRawHeader("Referer", probeUrl.toUtf8());
    request.setTransferTimeout(qMax(5, m_settings.requestTimeoutSec) * 1000);

    ++m_requestCount;
    emit logMessage(QStringLiteral("comment empty probe GET %1").arg(probeUrl));

    QNetworkReply *probeReply = m_network->get(request);
    m_activeReply = probeReply;
    QEventLoop loop;
    connect(probeReply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    m_activeReply = nullptr;

    const int statusCode = probeReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString html = QString::fromUtf8(probeReply->readAll());
    const ResponseClassification probeClassification = ResponseClassifier::classify(probeUrl, statusCode, html);
    if (classification != nullptr) {
        *classification = probeClassification;
    }

    if (m_stopRequested && probeReply->error() == QNetworkReply::OperationCanceledError) {
        probeReply->deleteLater();
        if (errorText != nullptr) {
            *errorText = QStringLiteral("stop requested");
        }
        return false;
    }

    if (probeReply->error() != QNetworkReply::NoError || statusCode < 200 || statusCode >= 300) {
        if (errorText != nullptr) {
            *errorText = QStringLiteral("http=%1 error=%2")
                             .arg(statusCode)
                             .arg(probeReply->errorString());
        }
        probeReply->deleteLater();
        return true;
    }

    if (isSessionRecoveryClass(probeClassification.responseClass)) {
        if (errorText != nullptr) {
            *errorText = sessionRecoveryMessage(probeClassification.responseClass);
        }
        probeReply->deleteLater();
        return true;
    }

    if (probeClassification.responseClass == ResponseClass::ForbiddenErrorPage && probeClassification.tombstoneCandidate) {
        if (errorText != nullptr) {
            *errorText = commentTombstoneReason(probeClassification, false);
        }
        probeReply->deleteLater();
        return true;
    }

    const ArticleDetailRecord detail = ArticleDetailParser::parse(probeUrl, html);
    int inferredCount = -1;
    if (detail.commentCountExpected >= 0) {
        inferredCount = detail.commentCountExpected;
    } else if (detail.detailCommentRowsObserved >= 0) {
        inferredCount = detail.detailCommentRowsObserved;
    }

    if (commentCountExpected != nullptr) {
        *commentCountExpected = inferredCount;
    }
    if (errorText != nullptr && inferredCount < 0) {
        *errorText = QStringLiteral("comment count not detected");
    }

    probeReply->deleteLater();
    return true;
}

QString CommentBackupWorker::fragmentUrl(const BrowseRecord &row) const
{
    return QStringLiteral("https://www.clien.net/service/board/%1/%2/comment?order=date&po=0&ps=999999")
        .arg(row.boardCd, row.articleSn);
}

bool CommentBackupWorker::waitForDelay(int minSec, int maxSec, bool batchAware, const QString &reason)
{
    int waitSec = minSec;
    if (maxSec > minSec) {
        waitSec = QRandomGenerator::global()->bounded(minSec, maxSec + 1);
    }

    if (batchAware && m_settings.batchSize > 0 && m_requestCount > 0 && (m_requestCount % m_settings.batchSize) == 0) {
        int batchRest = m_settings.batchRestMinSec;
        if (m_settings.batchRestMaxSec > m_settings.batchRestMinSec) {
            batchRest = QRandomGenerator::global()->bounded(m_settings.batchRestMinSec, m_settings.batchRestMaxSec + 1);
        }
        waitSec += batchRest;
        emit logMessage(QStringLiteral("batch rest: +%1s after %2 requests").arg(batchRest).arg(m_requestCount));
    }

    if (waitSec <= 0) {
        return !m_stopRequested;
    }

    emit logMessage(QStringLiteral("wait %1s before %2").arg(waitSec).arg(reason));
    int remainingMs = waitSec * 1000;
    while (remainingMs > 0) {
        if (m_stopRequested) {
            return false;
        }
        const int sliceMs = qMin(remainingMs, 200);
        QEventLoop loop;
        QTimer::singleShot(sliceMs, &loop, &QEventLoop::quit);
        loop.exec();
        remainingMs -= sliceMs;
    }
    return !m_stopRequested;
}

bool CommentBackupWorker::shouldRetry(const QString &requestKey, int statusCode, const QString &errorText)
{
    if (m_stopRequested) {
        return false;
    }
    const int currentRetry = m_retryCounts.value(requestKey, 0);
    const bool retriableStatus = statusCode == 0 || statusCode == 429 || statusCode >= 500;
    if (!retriableStatus || currentRetry >= m_settings.maxRetry) {
        return false;
    }

    m_retryCounts.insert(requestKey, currentRetry + 1);
    emit errorMessage(QStringLiteral("%1 | retry %2/%3 after %4s")
                          .arg(errorText)
                          .arg(currentRetry + 1)
                          .arg(m_settings.maxRetry)
                          .arg(m_settings.retryWaitDefaultSec));
    return waitForDelay(m_settings.retryWaitDefaultSec, m_settings.retryWaitDefaultSec, false, QStringLiteral("comment retry"));
}

QString CommentBackupWorker::imageFileExtension(const QString &url, const QByteArray &contentType) const
{
    const QString lowerUrl = url.toLower();
    if (lowerUrl.contains(QStringLiteral(".jpg")) || lowerUrl.contains(QStringLiteral(".jpeg"))) {
        return QStringLiteral(".jpg");
    }
    if (lowerUrl.contains(QStringLiteral(".png"))) {
        return QStringLiteral(".png");
    }
    if (lowerUrl.contains(QStringLiteral(".gif"))) {
        return QStringLiteral(".gif");
    }
    if (lowerUrl.contains(QStringLiteral(".webp"))) {
        return QStringLiteral(".webp");
    }

    const QByteArray lowerType = contentType.toLower();
    if (lowerType.contains("jpeg")) {
        return QStringLiteral(".jpg");
    }
    if (lowerType.contains("png")) {
        return QStringLiteral(".png");
    }
    if (lowerType.contains("gif")) {
        return QStringLiteral(".gif");
    }
    if (lowerType.contains("webp")) {
        return QStringLiteral(".webp");
    }

    return QStringLiteral(".bin");
}

QString CommentBackupWorker::mediaFileExtension(const QString &url, const QByteArray &contentType, const QString &fallbackKind) const
{
    const QString lowerUrl = url.toLower();
    if (lowerUrl.contains(QStringLiteral(".mp4"))) {
        return QStringLiteral(".mp4");
    }
    if (lowerUrl.contains(QStringLiteral(".webm"))) {
        return QStringLiteral(".webm");
    }
    if (lowerUrl.contains(QStringLiteral(".mov"))) {
        return QStringLiteral(".mov");
    }
    if (lowerUrl.contains(QStringLiteral(".gif"))) {
        return QStringLiteral(".gif");
    }

    const QByteArray lowerType = contentType.toLower();
    if (lowerType.contains("mp4")) {
        return QStringLiteral(".mp4");
    }
    if (lowerType.contains("webm")) {
        return QStringLiteral(".webm");
    }
    if (lowerType.contains("quicktime")) {
        return QStringLiteral(".mov");
    }
    if (lowerType.contains("gif")) {
        return QStringLiteral(".gif");
    }

    if (fallbackKind == QStringLiteral("gif")) {
        return QStringLiteral(".gif");
    }
    if (fallbackKind == QStringLiteral("video")) {
        return QStringLiteral(".mp4");
    }

    return QStringLiteral(".bin");
}
