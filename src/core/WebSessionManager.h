#pragma once

#include "core/BackupTypes.h"

#include <QHash>
#include <QNetworkCookie>
#include <QObject>
#include <QUrl>

class QWebEnginePage;
class QWebEngineProfile;

class WebSessionManager : public QObject
{
    Q_OBJECT

public:
    explicit WebSessionManager(const BackupSettings &settings, QObject *parent = nullptr);

    SessionState sessionState() const;
    QString stateSummary() const;
    QUrl loginUrl() const;
    QUrl myArticlesUrl() const;
    QWebEngineProfile *profile() const;
    int cookieCount() const;
    QList<QNetworkCookie> cookies() const;
    QString lastObservedUrl() const;

public slots:
    void applySettings(const BackupSettings &settings);
    void setSessionState(SessionState state, const QString &summary = QString());
    void markLoginPageOpened();
    bool exportCookies() const;
    bool importCookies();
    void inspectPage(QWebEnginePage *page);
    void autofillCredentials(QWebEnginePage *page, const QString &userId, const QString &password);

signals:
    void sessionStateChanged(SessionState state, const QString &summary);
    void cookieStateChanged(int cookieCount);

private:
    void configureProfilePaths(const QString &profileDir);
    void classifyPageHtml(const QUrl &url, const QString &html);
    QString cookieKey(const QNetworkCookie &cookie) const;
    QString buildSummary(SessionState state, const QString &detail = QString()) const;

    QWebEngineProfile *m_profile;
    SessionState m_state = SessionState::Unknown;
    QString m_summary = QStringLiteral("세션 상태 미확인");
    QString m_cookieExportPath;
    QString m_lastObservedUrl;
    QHash<QString, QNetworkCookie> m_cookies;
};
