#pragma once

#include <QWidget>

class QLabel;
class QPushButton;
class QWebEngineView;
class QTextBrowser;
class FilteredWebEnginePage;
class WebSessionManager;
class SettingsManager;
class StderrCapture;

class LoginWidget : public QWidget
{
    Q_OBJECT

public:
    explicit LoginWidget(SettingsManager *settingsManager,
                         StderrCapture *stderrCapture,
                         WebSessionManager *webSessionManager,
                         QWidget *parent = nullptr);
    ~LoginWidget() override;
    void prepareForShutdown();

private slots:
    void openLoginPage();
    void autofillCredentials();
    void saveSession();
    void loadSession();
    void checkSession();
    void handleLoadFinished(bool ok);
    void updateSessionState();
    void handleSessionStateChanged();
    void handleConsoleMessage(const QString &severity,
                              const QString &category,
                              const QString &message,
                              int lineNumber,
                              const QString &sourceId);
    void handleSystemDiagnostic(const QString &severity,
                                const QString &category,
                                const QString &message);

private:
    SettingsManager *m_settingsManager;
    StderrCapture *m_stderrCapture;
    WebSessionManager *m_webSessionManager;

    QLabel *m_sessionStateLabel;
    QPushButton *m_openLoginButton;
    QPushButton *m_autofillButton;
    QPushButton *m_checkSessionButton;
    QPushButton *m_saveSessionButton;
    QPushButton *m_loadSessionButton;
    QLabel *m_cookieStateLabel;
    QLabel *m_urlLabel;
    QLabel *m_consoleSummaryLabel;
    QLabel *m_systemSummaryLabel;
    QTextBrowser *m_consoleView;
    QWebEngineView *m_webView;
    FilteredWebEnginePage *m_page;
};
