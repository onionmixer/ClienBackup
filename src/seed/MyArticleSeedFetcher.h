#pragma once

#include "core/BackupTypes.h"

#include <QHash>
#include <QObject>
#include <QPointer>

class QNetworkAccessManager;
class QNetworkCookieJar;
class QNetworkReply;
class StorageManager;
class WebSessionManager;

class MyArticleSeedFetcher : public QObject
{
    Q_OBJECT

public:
    explicit MyArticleSeedFetcher(WebSessionManager *sessionManager,
                                  StorageManager *storageManager,
                                  QObject *parent = nullptr);

    bool isBusy() const;

public slots:
    void applySettings(const BackupSettings &settings);
    void fetchProbePage();
    void fetchInitialSeedPages();
    void resumeSeedPages();
    void requestStop();

signals:
    void busyStateChanged(bool busy);
    void logMessage(const QString &message);
    void errorMessage(const QString &message);
    void seedPageReady(const SeedPageSnapshot &snapshot);
    void pageParsed(SeedPageType type, int pageNo, int itemCount, int lastPageNo, const QString &parserVersion);
    void finished(bool success, const QString &summary);
    void stopped(const QString &summary);

private:
    enum class Mode {
        Idle,
        Probe,
        Analyze
    };

    void finishStopped(const QString &summary);
    void start(Mode mode, bool resumeExisting = false);
    void syncCookies();
    bool waitForDelay(int minSec, int maxSec, bool batchAware, const QString &reason);
    bool shouldRetry(const QString &requestKey, int statusCode, const QString &errorText);
    void fetchPage(SeedPageType type, int pageNo);
    void handleReply(SeedPageType type, int pageNo, QNetworkReply *reply);
    QString pageUrl(SeedPageType type, int pageNo) const;

    WebSessionManager *m_sessionManager;
    StorageManager *m_storageManager;
    QNetworkAccessManager *m_network;
    QNetworkCookieJar *m_cookieJar;
    Mode m_mode = Mode::Idle;
    bool m_busy = false;
    bool m_stopRequested = false;
    int m_totalDiscovered = 0;
    int m_requestCount = 0;
    int m_nextPageNo = 0;
    int m_lastPageNo = 0;
    BackupSettings m_settings;
    QHash<QString, int> m_retryCounts;
    QPointer<QNetworkReply> m_activeReply;
};
