#pragma once

#include <QtWebEngineWidgets/QWebEnginePage>

class FilteredWebEnginePage : public QWebEnginePage
{
    Q_OBJECT

public:
    explicit FilteredWebEnginePage(QWebEngineProfile *profile, QObject *parent = nullptr);

signals:
    void consoleMessageCaptured(const QString &severity,
                               const QString &category,
                               const QString &message,
                               int lineNumber,
                               const QString &sourceId);

protected:
    void javaScriptConsoleMessage(JavaScriptConsoleMessageLevel level,
                                  const QString &message,
                                  int lineNumber,
                                  const QString &sourceID) override;
};
