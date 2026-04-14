#include "core/WebSessionManager.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkCookie>
#include <QSaveFile>
#include <QtWebEngineWidgets/QWebEnginePage>
#include <QtWebEngineWidgets/QWebEngineProfile>
#include <QtWebEngineWidgets/QWebEngineScript>
#include <QtWebEngineWidgets/QWebEngineScriptCollection>
#include <QtWebEngineCore/QWebEngineCookieStore>

namespace {
QString cookieExpirationString(const QNetworkCookie &cookie)
{
    return cookie.expirationDate().isValid()
        ? cookie.expirationDate().toString(Qt::ISODateWithMs)
        : QString();
}
}

WebSessionManager::WebSessionManager(const BackupSettings &settings, QObject *parent)
    : QObject(parent)
    , m_profile(new QWebEngineProfile(QStringLiteral("clien_backup"), this))
{
    m_profile->setPersistentCookiesPolicy(QWebEngineProfile::ForcePersistentCookies);
    m_profile->setHttpCacheType(QWebEngineProfile::DiskHttpCache);

    QWebEngineScript randomUuidPolyfill;
    randomUuidPolyfill.setName(QStringLiteral("clien_randomuuid_polyfill"));
    randomUuidPolyfill.setInjectionPoint(QWebEngineScript::DocumentCreation);
    randomUuidPolyfill.setRunsOnSubFrames(true);
    randomUuidPolyfill.setWorldId(QWebEngineScript::MainWorld);
    randomUuidPolyfill.setSourceCode(QStringLiteral(R"JS(
        (function() {
            if (typeof window.crypto === 'undefined') {
                window.crypto = {};
            }
            if (typeof window.crypto.getRandomValues !== 'function') {
                window.crypto.getRandomValues = function(buffer) {
                    for (var i = 0; i < buffer.length; ++i) {
                        buffer[i] = Math.floor(Math.random() * 256);
                    }
                    return buffer;
                };
            }
            if (typeof window.crypto.randomUUID === 'function') {
                return;
            }
            window.crypto.randomUUID = function() {
                var bytes = new Uint8Array(16);
                window.crypto.getRandomValues(bytes);
                bytes[6] = (bytes[6] & 0x0f) | 0x40;
                bytes[8] = (bytes[8] & 0x3f) | 0x80;
                var hex = [];
                for (var i = 0; i < bytes.length; ++i) {
                    hex.push((bytes[i] + 0x100).toString(16).slice(1));
                }
                return hex[0] + hex[1] + hex[2] + hex[3] + "-"
                     + hex[4] + hex[5] + "-"
                     + hex[6] + hex[7] + "-"
                     + hex[8] + hex[9] + "-"
                     + hex[10] + hex[11] + hex[12] + hex[13] + hex[14] + hex[15];
            };
        })();
    )JS"));
    m_profile->scripts()->insert(randomUuidPolyfill);

    connect(m_profile->cookieStore(), &QWebEngineCookieStore::cookieAdded, this, [this](const QNetworkCookie &cookie) {
        m_cookies.insert(cookieKey(cookie), cookie);
        m_summary = buildSummary(m_state);
        emit cookieStateChanged(m_cookies.size());
        emit sessionStateChanged(m_state, m_summary);
    });
    connect(m_profile->cookieStore(), &QWebEngineCookieStore::cookieRemoved, this, [this](const QNetworkCookie &cookie) {
        m_cookies.remove(cookieKey(cookie));
        m_summary = buildSummary(m_state);
        emit cookieStateChanged(m_cookies.size());
        emit sessionStateChanged(m_state, m_summary);
    });

    applySettings(settings);
}

SessionState WebSessionManager::sessionState() const
{
    return m_state;
}

QString WebSessionManager::stateSummary() const
{
    return m_summary;
}

QUrl WebSessionManager::loginUrl() const
{
    return QUrl(QStringLiteral("https://www.clien.net/service/auth/login"));
}

QUrl WebSessionManager::myArticlesUrl() const
{
    return QUrl(QStringLiteral("https://www.clien.net/service/mypage/myArticle?type=articles&po=0"));
}

QWebEngineProfile *WebSessionManager::profile() const
{
    return m_profile;
}

int WebSessionManager::cookieCount() const
{
    return m_cookies.size();
}

QList<QNetworkCookie> WebSessionManager::cookies() const
{
    return m_cookies.values();
}

QString WebSessionManager::lastObservedUrl() const
{
    return m_lastObservedUrl;
}

void WebSessionManager::applySettings(const BackupSettings &settings)
{
    m_cookieExportPath = settings.cookieExportPath;
    configureProfilePaths(settings.webEngineProfileDir);
}

void WebSessionManager::setSessionState(SessionState state, const QString &summary)
{
    m_state = state;
    if (!summary.isEmpty()) {
        m_summary = summary;
    } else {
        m_summary = toString(state);
    }
    emit sessionStateChanged(m_state, m_summary);
}

void WebSessionManager::markLoginPageOpened()
{
    m_lastObservedUrl = loginUrl().toString();
    setSessionState(SessionState::LoggedOut, buildSummary(SessionState::LoggedOut, QStringLiteral("로그인 페이지 열림")));
}

bool WebSessionManager::exportCookies() const
{
    if (m_cookieExportPath.isEmpty()) {
        return false;
    }

    QFileInfo info(m_cookieExportPath);
    QDir().mkpath(info.absolutePath());

    QJsonArray cookies;
    for (const QNetworkCookie &cookie : m_cookies) {
        QJsonObject item;
        item.insert(QStringLiteral("name"), QString::fromUtf8(cookie.name()));
        item.insert(QStringLiteral("value"), QString::fromUtf8(cookie.value()));
        item.insert(QStringLiteral("domain"), cookie.domain());
        item.insert(QStringLiteral("path"), cookie.path());
        item.insert(QStringLiteral("secure"), cookie.isSecure());
        item.insert(QStringLiteral("http_only"), cookie.isHttpOnly());
        item.insert(QStringLiteral("session"), cookie.isSessionCookie());
        item.insert(QStringLiteral("expiration"), cookieExpirationString(cookie));
        cookies.append(item);
    }

    QJsonObject documentRoot;
    documentRoot.insert(QStringLiteral("cookie_count"), cookies.size());
    documentRoot.insert(QStringLiteral("last_observed_url"), m_lastObservedUrl);
    documentRoot.insert(QStringLiteral("cookies"), cookies);

    QSaveFile file(m_cookieExportPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }

    file.write(QJsonDocument(documentRoot).toJson(QJsonDocument::Indented));
    return file.commit();
}

bool WebSessionManager::importCookies()
{
    if (m_cookieExportPath.isEmpty()) {
        return false;
    }

    QFile file(m_cookieExportPath);
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
        return false;
    }

    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    if (!document.isObject()) {
        return false;
    }

    const QJsonArray cookies = document.object().value(QStringLiteral("cookies")).toArray();
    for (const QJsonValue &cookieValue : cookies) {
        if (!cookieValue.isObject()) {
            continue;
        }

        const QJsonObject item = cookieValue.toObject();
        QNetworkCookie cookie(item.value(QStringLiteral("name")).toString().toUtf8(),
                              item.value(QStringLiteral("value")).toString().toUtf8());
        cookie.setDomain(item.value(QStringLiteral("domain")).toString());
        cookie.setPath(item.value(QStringLiteral("path")).toString());
        cookie.setSecure(item.value(QStringLiteral("secure")).toBool());
        cookie.setHttpOnly(item.value(QStringLiteral("http_only")).toBool());

        const QString expiration = item.value(QStringLiteral("expiration")).toString();
        if (!expiration.isEmpty()) {
            cookie.setExpirationDate(QDateTime::fromString(expiration, Qt::ISODateWithMs));
        }

        m_profile->cookieStore()->setCookie(cookie, QUrl(QStringLiteral("https://www.clien.net")));
        m_cookies.insert(cookieKey(cookie), cookie);
    }

    emit cookieStateChanged(m_cookies.size());
    setSessionState(SessionState::Unknown, buildSummary(SessionState::Unknown, QStringLiteral("저장된 쿠키 불러옴")));
    return true;
}

void WebSessionManager::inspectPage(QWebEnginePage *page)
{
    if (page == nullptr) {
        return;
    }

    const QUrl url = page->url();
    m_lastObservedUrl = url.toString();

    page->toHtml([this, url](const QString &html) {
        classifyPageHtml(url, html);
    });
}

void WebSessionManager::autofillCredentials(QWebEnginePage *page, const QString &userId, const QString &password)
{
    if (page == nullptr) {
        return;
    }

    const QJsonArray creds = QJsonArray{userId, password};
    const QString encodedCreds = QString::fromUtf8(QJsonDocument(creds).toJson(QJsonDocument::Compact));
    const QString script = QStringLiteral(R"JS(
        (() => {
            const creds = %1;
            const setValue = (selectors, value) => {
                for (const selector of selectors) {
                    const element = document.querySelector(selector);
                    if (!element) {
                        continue;
                    }
                    element.focus();
                    element.value = value;
                    element.dispatchEvent(new Event('input', { bubbles: true }));
                    element.dispatchEvent(new Event('change', { bubbles: true }));
                    return true;
                }
                return false;
            };

            return {
                idFilled: setValue(['#userId', 'input[name="userId"]', 'input[type="text"]'], creds[0]),
                passwordFilled: setValue(['#userPassword', 'input[name="userPassword"]', 'input[type="password"]'], creds[1])
            };
        })();
    )JS").arg(encodedCreds);

    page->runJavaScript(script, [this](const QVariant &) {
        setSessionState(m_state, buildSummary(m_state, QStringLiteral("로그인 입력값 자동 채움")));
    });
}

void WebSessionManager::configureProfilePaths(const QString &profileDir)
{
    if (profileDir.isEmpty()) {
        return;
    }

    QDir().mkpath(profileDir);
    QDir().mkpath(profileDir + QStringLiteral("/cache"));
    m_profile->setPersistentStoragePath(profileDir);
    m_profile->setCachePath(profileDir + QStringLiteral("/cache"));
}

void WebSessionManager::classifyPageHtml(const QUrl &url, const QString &html)
{
    const QString path = url.path();

    if (html.contains(QStringLiteral("이메일 인증")) || html.contains(QStringLiteral("email 인증"))) {
        setSessionState(SessionState::EmailVerificationRequired,
                        buildSummary(SessionState::EmailVerificationRequired, QStringLiteral("이메일 인증 필요")));
        return;
    }

    if (html.contains(QStringLiteral("2차 인증")) || html.contains(QStringLiteral("OTP"))) {
        setSessionState(SessionState::OtpRequired,
                        buildSummary(SessionState::OtpRequired, QStringLiteral("OTP 확인 필요")));
        return;
    }

    if (path.contains(QStringLiteral("/service/mypage/")) || html.contains(QStringLiteral("paging.getMyArticle"))) {
        setSessionState(SessionState::Ready,
                        buildSummary(SessionState::Ready, QStringLiteral("인증된 mypage 접근 확인")));
        return;
    }

    if (path.contains(QStringLiteral("/service/auth/login"))
        || (html.contains(QStringLiteral("userId")) && html.contains(QStringLiteral("userPassword")))) {
        setSessionState(SessionState::LoggedOut,
                        buildSummary(SessionState::LoggedOut, QStringLiteral("로그인 페이지 감지")));
        return;
    }

    setSessionState(SessionState::Unknown, buildSummary(SessionState::Unknown, QStringLiteral("페이지 판별 보류")));
}

QString WebSessionManager::cookieKey(const QNetworkCookie &cookie) const
{
    return QStringLiteral("%1|%2|%3")
        .arg(QString::fromUtf8(cookie.name()), cookie.domain(), cookie.path());
}

QString WebSessionManager::buildSummary(SessionState state, const QString &detail) const
{
    QString summary = QStringLiteral("%1 | cookies=%2")
                          .arg(toString(state))
                          .arg(m_cookies.size());
    if (!detail.isEmpty()) {
        summary += QStringLiteral(" | %1").arg(detail);
    }
    if (!m_lastObservedUrl.isEmpty()) {
        summary += QStringLiteral(" | url=%1").arg(m_lastObservedUrl);
    }
    return summary;
}
