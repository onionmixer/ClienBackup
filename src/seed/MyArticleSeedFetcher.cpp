#include "seed/MyArticleSeedFetcher.h"

#include "core/ResponseClassifier.h"
#include "core/StorageManager.h"
#include "core/WebSessionManager.h"
#include "parser/mypage/2026_04_13/MyArticleParser.h"

#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QTimer>
#include <QUrl>

MyArticleSeedFetcher::MyArticleSeedFetcher(WebSessionManager *sessionManager,
                                           StorageManager *storageManager,
                                           QObject *parent)
    : QObject(parent)
    , m_sessionManager(sessionManager)
    , m_storageManager(storageManager)
    , m_network(new QNetworkAccessManager(this))
    , m_cookieJar(new QNetworkCookieJar(this))
{
    m_network->setCookieJar(m_cookieJar);
}

bool MyArticleSeedFetcher::isBusy() const
{
    return m_busy;
}

void MyArticleSeedFetcher::applySettings(const BackupSettings &settings)
{
    m_settings = settings;
}

void MyArticleSeedFetcher::fetchProbePage()
{
    start(Mode::Probe, false);
}

void MyArticleSeedFetcher::fetchInitialSeedPages()
{
    start(Mode::Analyze, false);
}

void MyArticleSeedFetcher::resumeSeedPages()
{
    start(Mode::Analyze, true);
}

void MyArticleSeedFetcher::requestStop()
{
    if (!m_busy || m_stopRequested) {
        return;
    }

    m_stopRequested = true;
    emit logMessage(QStringLiteral("seed fetch stop requested"));
    if (m_activeReply != nullptr) {
        m_activeReply->abort();
    }
}

void MyArticleSeedFetcher::finishStopped(const QString &summary)
{
    m_busy = false;
    m_mode = Mode::Idle;
    m_activeReply = nullptr;
    emit busyStateChanged(false);
    emit stopped(summary);
}

void MyArticleSeedFetcher::start(Mode mode, bool resumeExisting)
{
    if (m_busy) {
        emit errorMessage(QStringLiteral("seed fetcher is busy"));
        return;
    }

    m_mode = mode;
    m_busy = true;
    m_stopRequested = false;
    m_totalDiscovered = 0;
    m_requestCount = 0;
    m_nextPageNo = 0;
    m_lastPageNo = 0;
    m_retryCounts.clear();
    m_activeReply = nullptr;
    emit busyStateChanged(true);
    syncCookies();

    if (m_sessionManager->cookieCount() <= 0) {
        m_busy = false;
        m_mode = Mode::Idle;
        emit busyStateChanged(false);
        emit errorMessage(QStringLiteral("쿠키가 없습니다. 로그인 후 세션 저장 또는 세션 불러오기를 먼저 진행하세요."));
        emit finished(false, QStringLiteral("쿠키 없음"));
        return;
    }

    emit logMessage(QStringLiteral("seed fetch start: mode=%1 cookies=%2")
                        .arg(mode == Mode::Probe ? QStringLiteral("probe") : QStringLiteral("analyze"))
                        .arg(m_sessionManager->cookieCount()));

    if (mode == Mode::Analyze) {
        if (resumeExisting) {
            m_nextPageNo = m_storageManager->nextSeedAnalysisPageNo();
            m_lastPageNo = m_storageManager->lastSeedAnalysisPageNo();
            m_totalDiscovered = m_storageManager->loadCrawlState(QStringLiteral("seed/articles/discovered_count")).toInt();
        } else {
            m_storageManager->clearCrawlState(QStringLiteral("seed/articles/next_page_no"));
            m_storageManager->clearCrawlState(QStringLiteral("seed/articles/last_page_no"));
            m_storageManager->clearCrawlState(QStringLiteral("seed/articles/discovered_count"));
        }
        emit logMessage(QStringLiteral("seed analyze cursor: next=%1 last=%2 discovered=%3 resume=%4")
                            .arg(m_nextPageNo)
                            .arg(m_lastPageNo)
                            .arg(m_totalDiscovered)
                            .arg(resumeExisting ? QStringLiteral("yes") : QStringLiteral("no")));
    }

    fetchPage(SeedPageType::Articles, m_nextPageNo);
}

void MyArticleSeedFetcher::syncCookies()
{
    m_cookieJar->deleteLater();
    m_cookieJar = new QNetworkCookieJar(this);
    m_network->setCookieJar(m_cookieJar);

    const QList<QNetworkCookie> cookies = m_sessionManager->cookies();
    for (const QNetworkCookie &cookie : cookies) {
        m_cookieJar->insertCookie(cookie);
    }
}

void MyArticleSeedFetcher::fetchPage(SeedPageType type, int pageNo)
{
    if (m_stopRequested) {
        finishStopped(QStringLiteral("seed fetch 중단됨: total=%1").arg(m_totalDiscovered));
        return;
    }
    if (!waitForDelay(m_settings.pageDelayMinSec, m_settings.pageDelayMaxSec, true,
                      QStringLiteral("seed page %1/%2").arg(toString(type)).arg(pageNo))) {
        finishStopped(QStringLiteral("seed fetch 중단됨: total=%1").arg(m_totalDiscovered));
        return;
    }

    QNetworkRequest request{QUrl(pageUrl(type, pageNo))};
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome Safari/537.36"));
    request.setRawHeader("Accept", "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8");
    request.setRawHeader("Referer", "https://www.clien.net/");
    request.setTransferTimeout(qMax(5, m_settings.requestTimeoutSec) * 1000);

    ++m_requestCount;
    emit logMessage(QStringLiteral("GET %1").arg(request.url().toString()));
    QNetworkReply *reply = m_network->get(request);
    m_activeReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, type, pageNo, reply]() {
        handleReply(type, pageNo, reply);
    });
}

void MyArticleSeedFetcher::handleReply(SeedPageType type, int pageNo, QNetworkReply *reply)
{
    m_activeReply = nullptr;
    const QString requestKey = QStringLiteral("%1:%2").arg(toString(type)).arg(pageNo);
    const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray body = reply->readAll();
    const QString html = QString::fromUtf8(body);
    const QString url = pageUrl(type, pageNo);
    const ResponseClassification classification = ResponseClassifier::classify(url, statusCode, html);

    if (m_storageManager != nullptr
        && (m_settings.saveRawHtml
            || classification.responseClass != ResponseClass::NormalHtml)) {
        m_storageManager->archiveFixture(QStringLiteral("mypage_%1").arg(toString(type)),
                                         url,
                                         classification.responseClass,
                                         html,
                                         MyArticleParser::version(),
                                         QStringLiteral("page=%1").arg(pageNo));
    }

    if (m_stopRequested && reply->error() == QNetworkReply::OperationCanceledError) {
        reply->deleteLater();
        finishStopped(QStringLiteral("seed fetch 중단됨: total=%1").arg(m_totalDiscovered));
        return;
    }

    if (reply->error() != QNetworkReply::NoError || statusCode < 200 || statusCode >= 300) {
        if (m_stopRequested) {
            reply->deleteLater();
            finishStopped(QStringLiteral("seed fetch 중단됨: total=%1").arg(m_totalDiscovered));
            return;
        }
        const QString errorText = QStringLiteral("seed fetch failed: type=%1 page=%2 http=%3 error=%4")
                                      .arg(toString(type))
                                      .arg(pageNo)
                                      .arg(statusCode)
                                      .arg(reply->errorString());
        reply->deleteLater();
        if (shouldRetry(requestKey, statusCode, errorText)) {
            fetchPage(type, pageNo);
            return;
        }
        emit errorMessage(errorText);
        m_busy = false;
        m_mode = Mode::Idle;
        emit busyStateChanged(false);
        emit finished(false, errorText);
        return;
    }

    const SeedPageSnapshot snapshot = MyArticleParser::parsePage(type, pageNo, html);
    m_totalDiscovered += snapshot.entryCount;

    emit seedPageReady(snapshot);
    emit pageParsed(type, pageNo, snapshot.entryCount, snapshot.lastPageNo, snapshot.parserVersion);
    emit logMessage(QStringLiteral("parsed type=%1 page=%2 entries=%3 lastPage=%4 parser=%5 total=%6")
                        .arg(toString(type))
                        .arg(pageNo)
                        .arg(snapshot.entryCount)
                        .arg(snapshot.lastPageNo)
                        .arg(snapshot.parserVersion)
                        .arg(m_totalDiscovered));

    for (const SeedRowRecord &row : snapshot.entries) {
        emit logMessage(QStringLiteral("seed row | type=%1 | article=%2 | comment=%3 | board=%4 | ts=%5 | title=%6")
                            .arg(toString(row.type),
                                 row.articleSn,
                                 row.commentSn.isEmpty() ? QStringLiteral("-") : row.commentSn,
                                 row.boardCd,
                                 row.timestampText,
                                 row.title.left(80)));
    }

    reply->deleteLater();
    m_retryCounts.remove(requestKey);

    if (m_stopRequested) {
        finishStopped(QStringLiteral("seed fetch 중단됨: total=%1").arg(m_totalDiscovered));
        return;
    }

    if (m_mode == Mode::Analyze) {
        m_lastPageNo = qMax(m_lastPageNo, snapshot.lastPageNo);
        if (snapshot.hasNextPage) {
            m_nextPageNo = pageNo + 1;
            m_storageManager->saveCrawlState(QStringLiteral("seed/articles/next_page_no"), QString::number(m_nextPageNo));
            m_storageManager->saveCrawlState(QStringLiteral("seed/articles/last_page_no"), QString::number(m_lastPageNo));
            m_storageManager->saveCrawlState(QStringLiteral("seed/articles/discovered_count"), QString::number(m_totalDiscovered));
            fetchPage(type, m_nextPageNo);
            return;
        }
        m_storageManager->clearCrawlState(QStringLiteral("seed/articles/next_page_no"));
        m_storageManager->clearCrawlState(QStringLiteral("seed/articles/last_page_no"));
        m_storageManager->clearCrawlState(QStringLiteral("seed/articles/discovered_count"));
    }

    const QString summary = QStringLiteral("seed fetch complete: mode=%1 total=%2")
                                .arg(m_mode == Mode::Probe ? QStringLiteral("probe") : QStringLiteral("analyze"))
                                .arg(m_totalDiscovered);
    m_busy = false;
    m_mode = Mode::Idle;
    emit busyStateChanged(false);
    emit finished(true, summary);
}

QString MyArticleSeedFetcher::pageUrl(SeedPageType type, int pageNo) const
{
    return QStringLiteral("https://www.clien.net/service/mypage/myArticle?type=%1&po=%2")
        .arg(toString(type))
        .arg(pageNo);
}

bool MyArticleSeedFetcher::waitForDelay(int minSec, int maxSec, bool batchAware, const QString &reason)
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

bool MyArticleSeedFetcher::shouldRetry(const QString &requestKey, int statusCode, const QString &errorText)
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
    return waitForDelay(m_settings.retryWaitDefaultSec, m_settings.retryWaitDefaultSec, false, QStringLiteral("seed retry"));
}
