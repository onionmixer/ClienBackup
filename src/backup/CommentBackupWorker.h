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

class CommentBackupWorker : public QObject
{
    Q_OBJECT

public:
    explicit CommentBackupWorker(StorageManager *storageManager,
                                 WebSessionManager *sessionManager,
                                 QObject *parent = nullptr);

    bool isBusy() const;

public slots:
    void applySettings(const BackupSettings &settings);
    void startFullBackup();
    void startIncrementalBackup();
    void startFailedRetryBackup(const QStringList &recordKeys);
    void requestStop();

signals:
    void busyStateChanged(bool busy);
    void logMessage(const QString &message);
    void errorMessage(const QString &message);
    void commentStored(const QString &commentSn, int revisionNo);
    void finished(bool success, const QString &summary);
    void stopped(const QString &summary);

private:
    void finishStopped(const QString &summary, const BrowseRecord *currentRow = nullptr);
    void start(bool onlyPending, const QStringList &recordKeys = {});
    void syncCookies();
    bool waitForDelay(int minSec, int maxSec, bool batchAware, const QString &reason);
    bool shouldRetry(const QString &requestKey, int statusCode, const QString &errorText);
    bool downloadImages(const BrowseRecord &row, CommentDetailRecord *detail, int plannedRevisionNo);
    bool downloadMedia(const BrowseRecord &row, CommentDetailRecord *detail, int plannedRevisionNo);
    void fetchNext();
    void handleReply(QNetworkReply *reply);
    bool probeExpectedCommentCount(const BrowseRecord &row, int *commentCountExpected, ResponseClassification *classification, QString *errorText);
    QString fragmentUrl(const BrowseRecord &row) const;
    QString imageFileExtension(const QString &url, const QByteArray &contentType) const;
    QString mediaFileExtension(const QString &url, const QByteArray &contentType, const QString &fallbackKind) const;

    StorageManager *m_storageManager;
    WebSessionManager *m_sessionManager;
    QNetworkAccessManager *m_network;
    QNetworkCookieJar *m_cookieJar;
    QList<BrowseRecord> m_queue;
    int m_index = 0;
    bool m_busy = false;
    bool m_stopRequested = false;
    int m_storedCount = 0;
    int m_requestCount = 0;
    BackupSettings m_settings;
    QHash<QString, int> m_retryCounts;
    QPointer<QNetworkReply> m_activeReply;
};
