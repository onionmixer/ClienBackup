#include "backup/ArticleBackupWorker.h"

#include "core/BackupTypes.h"
#include "core/RecordKey.h"
#include "core/ResponseClassifier.h"
#include "core/StorageManager.h"
#include "core/WebSessionManager.h"
#include "parser/article/2026_04_13/ArticleDetailParser.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QEventLoop>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QTimer>
#include <QUrl>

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
        return QStringLiteral("article fetch requires email verification");
    case ResponseClass::OtpRequiredPage:
        return QStringLiteral("article fetch requires OTP");
    case ResponseClass::CaptchaRequiredPage:
        return QStringLiteral("article fetch requires captcha/altcha");
    case ResponseClass::LoginPage:
    default:
        return QStringLiteral("article fetch redirected to login");
    }
}

QString articleTombstoneReason(const ResponseClassification &classification)
{
    if (classification.reasonCode == QStringLiteral("delete_view_forbidden")) {
        return QStringLiteral("delete_view_forbidden: 삭제 보기 경로에서 접근 금지");
    }
    if (classification.reasonCode == QStringLiteral("deleted_or_forbidden")) {
        return QStringLiteral("deleted_or_forbidden: 삭제되었거나 접근 금지된 게시글");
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
    return QStringLiteral("접근이 금지된 게시글 또는 삭제된 게시글");
}

QString articleFailurePayload(const BrowseRecord &row,
                             const QString &reasonCode,
                             const QString &message,
                             int httpStatus = 0,
                             const QString &responseReason = QString())
{
    QJsonObject payload;
    payload.insert(QStringLiteral("board_cd"), row.boardCd);
    payload.insert(QStringLiteral("article_sn"), row.articleSn);
    payload.insert(QStringLiteral("title"), row.title);
    payload.insert(QStringLiteral("source_url"), row.sourceUrl);
    payload.insert(QStringLiteral("canonical_url"), row.canonicalUrl);
    payload.insert(QStringLiteral("timestamp_text"), row.timestampText);
    payload.insert(QStringLiteral("last_failure_reason"), reasonCode);
    payload.insert(QStringLiteral("last_failure_message"), message);
    payload.insert(QStringLiteral("last_failure_at"), QDateTime::currentDateTime().toString(Qt::ISODateWithMs));
    if (httpStatus > 0) {
        payload.insert(QStringLiteral("last_failure_http_status"), httpStatus);
    }
    if (!responseReason.trimmed().isEmpty()) {
        payload.insert(QStringLiteral("last_failure_response_reason"), responseReason);
    }
    return QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact));
}
}

ArticleBackupWorker::ArticleBackupWorker(StorageManager *storageManager,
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

bool ArticleBackupWorker::isBusy() const
{
    return m_busy;
}

void ArticleBackupWorker::requestStop()
{
    if (!m_busy || m_stopRequested) {
        return;
    }

    m_stopRequested = true;
    emit logMessage(QStringLiteral("article backup stop requested"));
    if (m_activeReply != nullptr) {
        m_activeReply->abort();
    }
}

void ArticleBackupWorker::finishStopped(const QString &summary, const BrowseRecord *currentRow)
{
    if (currentRow != nullptr && !currentRow->recordKey.isEmpty()) {
        m_storageManager->setJobStatus(QStringLiteral("article"), currentRow->recordKey, QStringLiteral("queued"));
    }
    m_busy = false;
    m_activeReply = nullptr;
    emit busyStateChanged(false);
    emit stopped(summary);
}

void ArticleBackupWorker::applySettings(const BackupSettings &settings)
{
    m_settings = settings;
}

void ArticleBackupWorker::startFullBackup()
{
    start(false);
}

void ArticleBackupWorker::startIncrementalBackup()
{
    start(true);
}

void ArticleBackupWorker::startFailedRetryBackup(const QStringList &recordKeys)
{
    start(false, recordKeys);
}

void ArticleBackupWorker::start(bool onlyPending, const QStringList &recordKeys)
{
    if (m_busy) {
        emit errorMessage(QStringLiteral("article backup worker is busy"));
        return;
    }

    if (m_sessionManager->cookieCount() <= 0) {
        emit errorMessage(QStringLiteral("쿠키가 없습니다. article 백업 전에 로그인 세션을 확보하세요."));
        emit finished(false, QStringLiteral("쿠키 없음"));
        return;
    }

    m_onlyPending = onlyPending;
    if (!recordKeys.isEmpty()) {
        m_queue = m_storageManager->articleFailedRetryRecords(recordKeys);
    } else {
        m_queue = m_storageManager->articleSeedRecords(onlyPending);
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
        emit finished(true, QStringLiteral("백업할 article seed 가 없습니다."));
        return;
    }

    emit logMessage(QStringLiteral("article backup start: count=%1 mode=%2")
                        .arg(m_queue.size())
                        .arg(!recordKeys.isEmpty()
                                 ? QStringLiteral("failed_retry")
                                 : (onlyPending ? QStringLiteral("incremental") : QStringLiteral("full"))));
    fetchNext();
}

void ArticleBackupWorker::syncCookies()
{
    m_cookieJar->deleteLater();
    m_cookieJar = new QNetworkCookieJar(this);
    m_network->setCookieJar(m_cookieJar);

    const QList<QNetworkCookie> cookies = m_sessionManager->cookies();
    for (const QNetworkCookie &cookie : cookies) {
        m_cookieJar->insertCookie(cookie);
    }
}

void ArticleBackupWorker::fetchNext()
{
    if (m_stopRequested) {
        finishStopped(QStringLiteral("article backup 중단됨: stored=%1 pending=%2")
                          .arg(m_storedCount)
                          .arg(qMax(0, m_queue.size() - m_index)));
        return;
    }
    if (m_index >= m_queue.size()) {
        m_busy = false;
        emit busyStateChanged(false);
        emit finished(true, QStringLiteral("article backup complete: stored=%1").arg(m_storedCount));
        return;
    }

    const BrowseRecord row = m_queue.at(m_index);
    const QString url = row.canonicalUrl.isEmpty() ? row.sourceUrl : row.canonicalUrl;
    if (url.isEmpty()) {
        emit errorMessage(QStringLiteral("skip article without url: %1").arg(row.recordKey));
        m_storageManager->setJobStatus(QStringLiteral("article"), row.recordKey, QStringLiteral("skipped"));
        ++m_index;
        fetchNext();
        return;
    }

    if (!waitForDelay(m_settings.pageDelayMinSec, m_settings.pageDelayMaxSec, true,
                      QStringLiteral("article %1").arg(row.articleSn))) {
        finishStopped(QStringLiteral("article backup 중단됨: stored=%1 pending=%2")
                          .arg(m_storedCount)
                          .arg(qMax(0, m_queue.size() - m_index)),
                      &row);
        return;
    }
    m_storageManager->setJobStatus(QStringLiteral("article"), row.recordKey, QStringLiteral("running"));

    QNetworkRequest request{QUrl(url)};
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome Safari/537.36"));
    request.setRawHeader("Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8");
    request.setRawHeader("Referer", "https://www.clien.net/");
    request.setTransferTimeout(qMax(5, m_settings.requestTimeoutSec) * 1000);

    ++m_requestCount;
    emit logMessage(QStringLiteral("article GET %1").arg(url));
    QNetworkReply *reply = m_network->get(request);
    m_activeReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        handleReply(reply);
    });
}

void ArticleBackupWorker::handleReply(QNetworkReply *reply)
{
    const BrowseRecord row = m_queue.at(m_index);
    m_activeReply = nullptr;
    const QString requestKey = RecordKey::article(row.articleSn);
    const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString html = QString::fromUtf8(reply->readAll());
    const ResponseClassification classification = ResponseClassifier::classify(
        row.canonicalUrl.isEmpty() ? row.sourceUrl : row.canonicalUrl,
        statusCode,
        html);
    if (m_storageManager != nullptr
        && (m_settings.saveRawHtml
            || classification.responseClass != ResponseClass::NormalHtml)) {
        m_storageManager->archiveFixture(QStringLiteral("article_detail"),
                                         row.canonicalUrl.isEmpty() ? row.sourceUrl : row.canonicalUrl,
                                         classification.responseClass,
                                         html,
                                         ArticleDetailParser::version(),
                                         QStringLiteral("article_sn=%1").arg(row.articleSn));
    }

    if (m_stopRequested && reply->error() == QNetworkReply::OperationCanceledError) {
        reply->deleteLater();
        finishStopped(QStringLiteral("article backup 중단됨: stored=%1 pending=%2")
                          .arg(m_storedCount)
                          .arg(qMax(0, m_queue.size() - m_index)),
                      &row);
        return;
    }

    if (classification.responseClass == ResponseClass::ForbiddenErrorPage && (row.tombstone || classification.tombstoneCandidate)) {
        ArticleDetailRecord tombstoneDetail;
        tombstoneDetail.articleSn = row.articleSn;
        tombstoneDetail.boardCd = row.boardCd;
        tombstoneDetail.title = row.title;
        tombstoneDetail.sourceUrl = row.sourceUrl;
        tombstoneDetail.canonicalUrl = row.canonicalUrl;
        tombstoneDetail.parserVersion = ArticleDetailParser::version() + QStringLiteral("+tombstone");
        tombstoneDetail.createdAt = row.createdAt;
        tombstoneDetail.createdAtText = row.timestampText;
        tombstoneDetail.fetchedAt = QDateTime::currentDateTime();
        tombstoneDetail.tombstone = true;
        tombstoneDetail.tombstoneReason = articleTombstoneReason(classification);
        int revisionNo = 0;
        if (!m_storageManager->saveArticleRevision(tombstoneDetail, &revisionNo, qMax(1, row.latestRevisionNo + 1))) {
            m_storageManager->setSeedStatus(row.recordKey, QStringLiteral("tombstone"));
            m_storageManager->setJobStatus(QStringLiteral("article"), row.recordKey, QStringLiteral("tombstone"));
        }
        emit logMessage(QStringLiteral("article tombstone classified: article=%1 title=%2")
                            .arg(row.articleSn, classification.errorTitle));
        reply->deleteLater();
        ++m_index;
        fetchNext();
        return;
    }

    if (isSessionRecoveryClass(classification.responseClass)) {
        const QString summary = QStringLiteral("session recovery required: %1 | article=%2")
                                    .arg(sessionRecoveryMessage(classification.responseClass), row.articleSn);
        emit errorMessage(summary);
        m_storageManager->setJobStatus(QStringLiteral("article"),
                                       row.recordKey,
                                       QStringLiteral("retry_wait"),
                                       articleFailurePayload(row,
                                                            QStringLiteral("article_session_recovery_required"),
                                                            summary,
                                                            statusCode,
                                                            classification.reasonCode));
        m_busy = false;
        m_activeReply = nullptr;
        emit busyStateChanged(false);
        reply->deleteLater();
        emit finished(false, summary);
        return;
    }

    if (reply->error() != QNetworkReply::NoError || statusCode < 200 || statusCode >= 300) {
        if (m_stopRequested) {
            reply->deleteLater();
            finishStopped(QStringLiteral("article backup 중단됨: stored=%1 pending=%2")
                              .arg(m_storedCount)
                              .arg(qMax(0, m_queue.size() - m_index)),
                          &row);
            return;
        }
        const QString failureMessage = QStringLiteral("article fetch failed: article=%1 http=%2 error=%3")
                                           .arg(row.articleSn)
                                           .arg(statusCode)
                                           .arg(reply->errorString());
        emit errorMessage(failureMessage);
        reply->deleteLater();
        if (shouldRetry(requestKey,
                        statusCode,
                        QStringLiteral("article fetch failed: article=%1 http=%2").arg(row.articleSn).arg(statusCode))) {
            m_storageManager->setJobStatus(QStringLiteral("article"),
                                           row.recordKey,
                                           QStringLiteral("retry_wait"),
                                           articleFailurePayload(row,
                                                                QStringLiteral("article_fetch_retry_wait"),
                                                                failureMessage,
                                                                statusCode,
                                                                classification.reasonCode));
            fetchNext();
            return;
        }
        m_storageManager->setJobStatus(QStringLiteral("article"),
                                       row.recordKey,
                                       QStringLiteral("failed"),
                                       articleFailurePayload(row,
                                                            QStringLiteral("article_fetch_failed"),
                                                            failureMessage,
                                                            statusCode,
                                                            classification.reasonCode));
        ++m_index;
        fetchNext();
        return;
    }

    ArticleDetailRecord detail = ArticleDetailParser::parse(row.canonicalUrl.isEmpty() ? row.sourceUrl : row.canonicalUrl, html);
    if (detail.articleSn.isEmpty()) {
        detail.articleSn = row.articleSn;
    }
    if (detail.boardCd.isEmpty()) {
        detail.boardCd = row.boardCd;
    }
    if (detail.title.isEmpty()) {
        detail.title = row.title;
    }

    const int plannedRevisionNo = qMax(1, row.latestRevisionNo + 1);
    if (!downloadImages(row, &detail)) {
        if (!m_stopRequested) {
            emit errorMessage(QStringLiteral("article image download partial/failed: article=%1").arg(row.articleSn));
        }
    }

    int revisionNo = 0;
    if (!m_storageManager->saveArticleRevision(detail, &revisionNo, plannedRevisionNo)) {
        if (m_stopRequested) {
            reply->deleteLater();
            finishStopped(QStringLiteral("article backup 중단됨: stored=%1 pending=%2")
                              .arg(m_storedCount)
                              .arg(qMax(0, m_queue.size() - m_index)),
                          &row);
            return;
        }
        const QString failureMessage = QStringLiteral("article save failed: article=%1").arg(row.articleSn);
        emit errorMessage(failureMessage);
        m_storageManager->setJobStatus(QStringLiteral("article"),
                                       row.recordKey,
                                       QStringLiteral("failed"),
                                       articleFailurePayload(row,
                                                            QStringLiteral("article_save_failed"),
                                                            failureMessage,
                                                            statusCode,
                                                            classification.reasonCode));
        reply->deleteLater();
        ++m_index;
        fetchNext();
        return;
    }

    m_retryCounts.remove(requestKey);
    ++m_storedCount;
    emit articleStored(detail.articleSn, revisionNo, detail.images.size());
    emit logMessage(QStringLiteral("article stored: article=%1 revision=%2 images=%3")
                        .arg(detail.articleSn)
                        .arg(revisionNo)
                        .arg(detail.images.size()));

    reply->deleteLater();
    ++m_index;
    if (m_stopRequested) {
        finishStopped(QStringLiteral("article backup 중단됨: stored=%1 pending=%2")
                          .arg(m_storedCount)
                          .arg(qMax(0, m_queue.size() - m_index)));
        return;
    }
    fetchNext();
}

bool ArticleBackupWorker::downloadImages(const BrowseRecord &row, ArticleDetailRecord *detail)
{
    if (detail == nullptr) {
        return false;
    }

    const int plannedRevisionNo = qMax(1, row.latestRevisionNo + 1);
    const QString imageDir = QStringLiteral("%1/articles/%2/rev_%3/images")
                                 .arg(m_storageManager->backupRoot(),
                                      detail->articleSn,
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
        bool imageOk = false;
        for (int attempt = 0; attempt <= m_settings.maxRetry; ++attempt) {
            if (!waitForDelay(m_settings.imageDelayMinSec, m_settings.imageDelayMaxSec, false,
                              QStringLiteral("image %1/%2").arg(detail->articleSn).arg(i + 1))) {
                return false;
            }

            QNetworkRequest request{QUrl(imageUrl)};
            request.setHeader(QNetworkRequest::UserAgentHeader,
                              QStringLiteral("Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome Safari/537.36"));
            request.setRawHeader("Accept", "image/avif,image/webp,image/apng,image/*,*/*;q=0.8");
            request.setRawHeader("Referer", detail->canonicalUrl.toUtf8());
            request.setTransferTimeout(qMax(5, m_settings.requestTimeoutSec) * 1000);

            ++m_requestCount;
            QNetworkReply *imageReply = m_network->get(request);
            m_activeReply = imageReply;
            QEventLoop loop;
            connect(imageReply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
            loop.exec();
            m_activeReply = nullptr;

            const int statusCode = imageReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (m_stopRequested && imageReply->error() == QNetworkReply::OperationCanceledError) {
                imageReply->deleteLater();
                return false;
            }
            if (imageReply->error() == QNetworkReply::NoError && statusCode >= 200 && statusCode < 300) {
                bytes = imageReply->readAll();
                contentType = imageReply->header(QNetworkRequest::ContentTypeHeader).toByteArray();
                imageReply->deleteLater();
                imageOk = true;
                break;
            }

            emit errorMessage(QStringLiteral("image fetch failed: article=%1 image=%2 http=%3 error=%4")
                                  .arg(detail->articleSn)
                                  .arg(imageUrl)
                                  .arg(statusCode)
                                  .arg(imageReply->errorString()));
            imageReply->deleteLater();
            if (m_stopRequested) {
                return false;
            }
            if (attempt < m_settings.maxRetry && (statusCode == 0 || statusCode == 429 || statusCode >= 500)) {
                if (!waitForDelay(m_settings.retryWaitDefaultSec, m_settings.retryWaitDefaultSec, false,
                                  QStringLiteral("image retry"))) {
                    return false;
                }
                continue;
            }
            break;
        }

        if (!imageOk) {
            allOk = false;
            continue;
        }

        const QString extension = imageFileExtension(imageUrl, contentType);
        const QString fileName = QStringLiteral("%1%2").arg(i + 1, 3, 10, QChar('0')).arg(extension);
        const QString absolutePath = imageDir + QStringLiteral("/") + fileName;

        QFile file(absolutePath);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            emit errorMessage(QStringLiteral("image save failed: %1").arg(absolutePath));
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

bool ArticleBackupWorker::waitForDelay(int minSec, int maxSec, bool batchAware, const QString &reason)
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

bool ArticleBackupWorker::shouldRetry(const QString &requestKey, int statusCode, const QString &errorText)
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
    return waitForDelay(m_settings.retryWaitDefaultSec, m_settings.retryWaitDefaultSec, false, QStringLiteral("article retry"));
}

QString ArticleBackupWorker::imageFileExtension(const QString &url, const QByteArray &contentType) const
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
