#include "ui/LoginWidget.h"

#include "core/StderrCapture.h"
#include "core/SettingsManager.h"
#include "core/WebSessionManager.h"
#include "ui/FilteredWebEnginePage.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QPointer>
#include <QPushButton>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <QtWebEngineWidgets/QWebEnginePage>
#include <QtWebEngineWidgets/QWebEngineView>

LoginWidget::LoginWidget(SettingsManager *settingsManager,
                         StderrCapture *stderrCapture,
                         WebSessionManager *webSessionManager,
                         QWidget *parent)
    : QWidget(parent)
    , m_settingsManager(settingsManager)
    , m_stderrCapture(stderrCapture)
    , m_webSessionManager(webSessionManager)
{
    m_sessionStateLabel = new QLabel;
    m_openLoginButton = new QPushButton(QStringLiteral("로그인 페이지 열기"));
    m_autofillButton = new QPushButton(QStringLiteral("설정값 자동 입력"));
    m_checkSessionButton = new QPushButton(QStringLiteral("세션 상태 확인"));
    m_saveSessionButton = new QPushButton(QStringLiteral("세션 저장"));
    m_loadSessionButton = new QPushButton(QStringLiteral("세션 불러오기"));
    m_cookieStateLabel = new QLabel;
    m_urlLabel = new QLabel;
    m_consoleSummaryLabel = new QLabel(QStringLiteral("브라우저 진단: 아직 메시지 없음"));
    m_systemSummaryLabel = new QLabel(m_stderrCapture != nullptr
                                          ? m_stderrCapture->lastSummary()
                                          : QStringLiteral("시스템 진단: 사용 안 함"));
    m_consoleView = new QTextBrowser;
    m_consoleView->setOpenExternalLinks(true);
    m_consoleView->setMaximumHeight(140);
    m_webView = new QWebEngineView;
    m_page = new FilteredWebEnginePage(m_webSessionManager->profile(), m_webView);
    m_webView->setPage(m_page);

    auto *toolbar = new QHBoxLayout;
    toolbar->addWidget(m_openLoginButton);
    toolbar->addWidget(m_autofillButton);
    toolbar->addWidget(m_checkSessionButton);
    toolbar->addWidget(m_saveSessionButton);
    toolbar->addWidget(m_loadSessionButton);
    toolbar->addStretch(1);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_sessionStateLabel);
    layout->addWidget(m_cookieStateLabel);
    layout->addWidget(m_urlLabel);
    layout->addWidget(m_consoleSummaryLabel);
    layout->addWidget(m_systemSummaryLabel);
    layout->addLayout(toolbar);
    layout->addWidget(m_consoleView);
    layout->addWidget(m_webView, 1);

    connect(m_openLoginButton, &QPushButton::clicked, this, &LoginWidget::openLoginPage);
    connect(m_autofillButton, &QPushButton::clicked, this, &LoginWidget::autofillCredentials);
    connect(m_checkSessionButton, &QPushButton::clicked, this, &LoginWidget::updateSessionState);
    connect(m_checkSessionButton, &QPushButton::clicked, this, &LoginWidget::checkSession);
    connect(m_saveSessionButton, &QPushButton::clicked, this, &LoginWidget::saveSession);
    connect(m_loadSessionButton, &QPushButton::clicked, this, &LoginWidget::loadSession);
    connect(m_webSessionManager, &WebSessionManager::sessionStateChanged, this, &LoginWidget::handleSessionStateChanged);
    connect(m_page, &QWebEnginePage::loadFinished, this, &LoginWidget::handleLoadFinished);
    connect(m_page, &QWebEnginePage::urlChanged, this, &LoginWidget::updateSessionState);
    connect(m_page, &FilteredWebEnginePage::consoleMessageCaptured, this, &LoginWidget::handleConsoleMessage);
    if (m_stderrCapture != nullptr) {
        connect(m_stderrCapture, &StderrCapture::diagnosticCaptured,
                this, &LoginWidget::handleSystemDiagnostic);
    }

    handleSessionStateChanged();
}

LoginWidget::~LoginWidget()
{
    prepareForShutdown();
}

void LoginWidget::prepareForShutdown()
{
    if (m_webView == nullptr) {
        m_page = nullptr;
        return;
    }

    if (m_page != nullptr) {
        disconnect(m_page, nullptr, this, nullptr);
    }

    m_webView->stop();

    if (layout() != nullptr) {
        layout()->removeWidget(m_webView);
    }

    delete m_webView;
    m_webView = nullptr;
    m_page = nullptr;
}

void LoginWidget::openLoginPage()
{
    m_webView->load(m_webSessionManager->loginUrl());
    m_webSessionManager->markLoginPageOpened();
}

void LoginWidget::autofillCredentials()
{
    const BackupSettings settings = m_settingsManager->settings();
    m_webSessionManager->autofillCredentials(m_page, settings.userId, settings.password);
}

void LoginWidget::saveSession()
{
    const bool saved = m_webSessionManager->exportCookies();
    m_sessionStateLabel->setText(saved
                                     ? QStringLiteral("세션 상태: 쿠키 저장 완료")
                                     : QStringLiteral("세션 상태: 쿠키 저장 실패"));
    updateSessionState();
}

void LoginWidget::loadSession()
{
    const bool loaded = m_webSessionManager->importCookies();
    m_sessionStateLabel->setText(loaded
                                     ? QStringLiteral("세션 상태: 쿠키 불러오기 완료")
                                     : QStringLiteral("세션 상태: 쿠키 불러오기 실패"));
    updateSessionState();
}

void LoginWidget::checkSession()
{
    m_webView->load(m_webSessionManager->myArticlesUrl());
}

void LoginWidget::handleLoadFinished(bool ok)
{
    if (!ok) {
        m_sessionStateLabel->setText(QStringLiteral("세션 상태: 페이지 로드 실패"));
        return;
    }

    m_webSessionManager->inspectPage(m_page);
}

void LoginWidget::updateSessionState()
{
    const QString summary = QStringLiteral("현재 상태: %1").arg(m_webSessionManager->stateSummary());
    m_sessionStateLabel->setText(summary);
    m_cookieStateLabel->setText(QStringLiteral("쿠키 수: %1").arg(m_webSessionManager->cookieCount()));
    if (m_page == nullptr) {
        m_urlLabel->setText(QStringLiteral("현재 URL: -"));
        return;
    }
    m_urlLabel->setText(QStringLiteral("현재 URL: %1")
                            .arg(m_page->url().isEmpty() ? QStringLiteral("-") : m_page->url().toString()));
}

void LoginWidget::handleSessionStateChanged()
{
    if (m_page == nullptr) {
        m_sessionStateLabel->setText(QStringLiteral("세션 상태: 종료 준비"));
        m_cookieStateLabel->setText(QStringLiteral("쿠키 수: %1").arg(m_webSessionManager->cookieCount()));
        m_urlLabel->setText(QStringLiteral("현재 URL: -"));
        return;
    }
    const QString summary = QStringLiteral("세션 상태: %1").arg(m_webSessionManager->stateSummary());
    m_sessionStateLabel->setText(summary);
    m_cookieStateLabel->setText(QStringLiteral("쿠키 수: %1").arg(m_webSessionManager->cookieCount()));
    m_urlLabel->setText(QStringLiteral("현재 URL: %1")
                            .arg(m_page->url().isEmpty() ? QStringLiteral("-") : m_page->url().toString()));
}

void LoginWidget::handleConsoleMessage(const QString &severity,
                                       const QString &category,
                                       const QString &message,
                                       int lineNumber,
                                       const QString &sourceId)
{
    QString color = QStringLiteral("#444444");
    QString label = QStringLiteral("참고");
    if (severity == QStringLiteral("warn")) {
        color = QStringLiteral("#b26a00");
        label = QStringLiteral("주의");
    } else if (severity == QStringLiteral("error")) {
        color = QStringLiteral("#b42318");
        label = QStringLiteral("이상");
    }

    const QString sourceText = sourceId.isEmpty() ? QStringLiteral("-") : sourceId;
    const QString lineHtml = QStringLiteral(
        "<div style=\"margin:2px 0;\">"
        "<span style=\"display:inline-block; min-width:42px; color:%1; font-weight:700;\">[%2]</span> "
        "<span style=\"color:#555;\">(%3:%4)</span> "
        "<span style=\"color:#111;\">%5</span>"
        "</div>")
                                 .arg(color,
                                      label,
                                      category.toHtmlEscaped(),
                                      QString::number(lineNumber),
                                      message.toHtmlEscaped());
    m_consoleView->append(lineHtml);

    if (severity == QStringLiteral("error")) {
        m_consoleSummaryLabel->setText(QStringLiteral("브라우저 진단: 이상 메시지 감지됨 - %1").arg(category));
    } else if (severity == QStringLiteral("warn")) {
        m_consoleSummaryLabel->setText(QStringLiteral("브라우저 진단: 주의 메시지 있음 - %1").arg(category));
    } else if (m_consoleSummaryLabel->text().contains(QStringLiteral("아직 메시지 없음"))) {
        m_consoleSummaryLabel->setText(QStringLiteral("브라우저 진단: 참고 메시지 있음"));
    }
}

void LoginWidget::handleSystemDiagnostic(const QString &severity,
                                         const QString &category,
                                         const QString &message)
{
    QString color = QStringLiteral("#444444");
    QString label = QStringLiteral("시스템-참고");
    if (severity == QStringLiteral("warn")) {
        color = QStringLiteral("#b26a00");
        label = QStringLiteral("시스템-주의");
    } else if (severity == QStringLiteral("error")) {
        color = QStringLiteral("#b42318");
        label = QStringLiteral("시스템-이상");
    }

    const QString lineHtml = QStringLiteral(
        "<div style=\"margin:2px 0;\">"
        "<span style=\"display:inline-block; min-width:72px; color:%1; font-weight:700;\">[%2]</span> "
        "<span style=\"color:#555;\">(%3)</span> "
        "<span style=\"color:#111;\">%4</span>"
        "</div>")
                                 .arg(color,
                                      label,
                                      category.toHtmlEscaped(),
                                      message.toHtmlEscaped());
    m_consoleView->append(lineHtml);

    if (severity == QStringLiteral("error")) {
        m_systemSummaryLabel->setText(QStringLiteral("시스템 진단: 이상 메시지 감지됨 - %1").arg(category));
    } else if (severity == QStringLiteral("warn")) {
        m_systemSummaryLabel->setText(QStringLiteral("시스템 진단: 주의 메시지 있음 - %1").arg(category));
    } else if (m_systemSummaryLabel->text().contains(QStringLiteral("아직 메시지 없음"))) {
        m_systemSummaryLabel->setText(QStringLiteral("시스템 진단: 참고 메시지 있음"));
    }
}
