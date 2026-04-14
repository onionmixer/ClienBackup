#include "ui/FilteredWebEnginePage.h"

namespace {
struct ConsoleClassification {
    QString severity;
    QString category;
    QString message;
};

ConsoleClassification classifyConsoleMessage(QWebEnginePage::JavaScriptConsoleMessageLevel level,
                                             const QString &message)
{
    ConsoleClassification result;
    result.message = message;

    if (message.contains(QStringLiteral("crypto.randomUUID is not a function"), Qt::CaseInsensitive)) {
        result.severity = QStringLiteral("error");
        result.category = QStringLiteral("runtime_compatibility");
        return result;
    }
    if (message.contains(QStringLiteral("Uncaught TypeError"), Qt::CaseInsensitive)
        || message.contains(QStringLiteral("Uncaught ReferenceError"), Qt::CaseInsensitive)
        || message.contains(QStringLiteral("Failed to load resource"), Qt::CaseInsensitive)) {
        result.severity = QStringLiteral("warn");
        result.category = QStringLiteral("page_script_error");
        return result;
    }
    if (message.contains(QStringLiteral("Synchronous XMLHttpRequest on the main thread is deprecated"), Qt::CaseInsensitive)) {
        result.severity = QStringLiteral("info");
        result.category = QStringLiteral("third_party_deprecation");
        return result;
    }
    if (message.contains(QStringLiteral("[Report Only]"), Qt::CaseInsensitive)
        && (message.contains(QStringLiteral("Content Security Policy"), Qt::CaseInsensitive)
            || message.contains(QStringLiteral("frame-ancestors"), Qt::CaseInsensitive)
            || message.contains(QStringLiteral("Refused to frame"), Qt::CaseInsensitive))) {
        result.severity = QStringLiteral("info");
        result.category = QStringLiteral("third_party_csp_report_only");
        return result;
    }
    if (message.contains(QStringLiteral("Refused to frame"), Qt::CaseInsensitive)
        || message.contains(QStringLiteral("frame-ancestors"), Qt::CaseInsensitive)) {
        result.severity = QStringLiteral("warn");
        result.category = QStringLiteral("external_frame_blocked");
        return result;
    }
    if (message.contains(QStringLiteral("Powered by AMP"), Qt::CaseInsensitive)
        || message.contains(QStringLiteral("AMP ⚡ HTML"), Qt::CaseInsensitive)) {
        result.severity = QStringLiteral("info");
        result.category = QStringLiteral("page_framework_info");
        return result;
    }
    if (message.contains(QStringLiteral("googletag.encryptedSignalProviders"), Qt::CaseInsensitive)
        || message.contains(QStringLiteral("secureSignalProviders"), Qt::CaseInsensitive)
        || message.contains(QStringLiteral("[GPT]"), Qt::CaseInsensitive)) {
        result.severity = QStringLiteral("info");
        result.category = QStringLiteral("third_party_ads");
        return result;
    }

    switch (level) {
    case QWebEnginePage::InfoMessageLevel:
        result.severity = QStringLiteral("info");
        result.category = QStringLiteral("page_info");
        break;
    case QWebEnginePage::WarningMessageLevel:
        result.severity = QStringLiteral("warn");
        result.category = QStringLiteral("page_warning");
        break;
    case QWebEnginePage::ErrorMessageLevel:
    default:
        result.severity = QStringLiteral("error");
        result.category = QStringLiteral("page_error");
        break;
    }

    return result;
}
}

FilteredWebEnginePage::FilteredWebEnginePage(QWebEngineProfile *profile, QObject *parent)
    : QWebEnginePage(profile, parent)
{
}

void FilteredWebEnginePage::javaScriptConsoleMessage(JavaScriptConsoleMessageLevel level,
                                                     const QString &message,
                                                     int lineNumber,
                                                     const QString &sourceID)
{
    const ConsoleClassification classification = classifyConsoleMessage(level, message);
    emit consoleMessageCaptured(classification.severity,
                                classification.category,
                                classification.message,
                                lineNumber,
                                sourceID);
}
