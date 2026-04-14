#include "core/StderrCapture.h"

#include <QSocketNotifier>

#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <unistd.h>
#endif

namespace {
struct StderrClassification {
    QString severity;
    QString category;
};

StderrClassification classifyStderrLine(const QString &line)
{
    if (line.contains(QStringLiteral("nss_util.cc"), Qt::CaseInsensitive)
        && line.contains(QStringLiteral("NSS error code"), Qt::CaseInsensitive)) {
        return {QStringLiteral("warn"), QStringLiteral("system_tls_root_store")};
    }
    if (line.contains(QStringLiteral("Release of profile requested but WebEnginePage still not deleted"), Qt::CaseInsensitive)) {
        return {QStringLiteral("error"), QStringLiteral("webengine_shutdown_order")};
    }
    if (line.contains(QStringLiteral("zygote"), Qt::CaseInsensitive)
        || line.contains(QStringLiteral("sandbox"), Qt::CaseInsensitive)) {
        return {QStringLiteral("warn"), QStringLiteral("chromium_runtime")};
    }
    return {QStringLiteral("info"), QStringLiteral("system_stderr")};
}
}

StderrCapture::StderrCapture(QObject *parent)
    : QObject(parent)
{
    install();
}

StderrCapture::~StderrCapture()
{
    restore();
}

bool StderrCapture::isInstalled() const
{
    return m_installed;
}

QString StderrCapture::lastSummary() const
{
    return m_lastSummary;
}

void StderrCapture::handleReadyRead()
{
#ifdef Q_OS_UNIX
    if (m_pipeReadFd < 0) {
        return;
    }

    char buffer[4096];
    const ssize_t bytesRead = ::read(m_pipeReadFd, buffer, sizeof(buffer));
    if (bytesRead <= 0) {
        return;
    }

    if (m_originalStderrFd >= 0) {
        (void)::write(m_originalStderrFd, buffer, static_cast<size_t>(bytesRead));
    }
    processChunk(QByteArray(buffer, static_cast<int>(bytesRead)));
#endif
}

void StderrCapture::install()
{
#ifdef Q_OS_UNIX
    if (m_installed) {
        return;
    }

    int pipeFds[2] = {-1, -1};
    if (::pipe(pipeFds) != 0) {
        return;
    }

    m_originalStderrFd = ::dup(STDERR_FILENO);
    if (m_originalStderrFd < 0) {
        ::close(pipeFds[0]);
        ::close(pipeFds[1]);
        return;
    }

    m_pipeReadFd = pipeFds[0];
    m_pipeWriteFd = pipeFds[1];
    ::fcntl(m_pipeReadFd, F_SETFL, ::fcntl(m_pipeReadFd, F_GETFL, 0) | O_NONBLOCK);

    if (::dup2(m_pipeWriteFd, STDERR_FILENO) < 0) {
        restore();
        return;
    }

    m_notifier = new QSocketNotifier(m_pipeReadFd, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &StderrCapture::handleReadyRead);
    m_installed = true;
#endif
}

void StderrCapture::restore()
{
#ifdef Q_OS_UNIX
    if (m_notifier != nullptr) {
        m_notifier->setEnabled(false);
        m_notifier->deleteLater();
        m_notifier = nullptr;
    }

    if (m_originalStderrFd >= 0) {
        ::dup2(m_originalStderrFd, STDERR_FILENO);
        ::close(m_originalStderrFd);
        m_originalStderrFd = -1;
    }
    if (m_pipeReadFd >= 0) {
        ::close(m_pipeReadFd);
        m_pipeReadFd = -1;
    }
    if (m_pipeWriteFd >= 0) {
        ::close(m_pipeWriteFd);
        m_pipeWriteFd = -1;
    }
    m_installed = false;
#endif
}

void StderrCapture::processChunk(const QByteArray &chunk)
{
    m_buffer += chunk;

    int newlineIndex = -1;
    while ((newlineIndex = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray lineBytes = m_buffer.left(newlineIndex);
        m_buffer.remove(0, newlineIndex + 1);
        processLine(QString::fromLocal8Bit(lineBytes).trimmed());
    }
}

void StderrCapture::processLine(const QString &line)
{
    if (line.isEmpty()) {
        return;
    }

    const StderrClassification classification = classifyStderrLine(line);
    if (classification.severity == QStringLiteral("error")) {
        m_lastSummary = QStringLiteral("시스템 진단: 이상 메시지 감지됨 - %1").arg(classification.category);
    } else if (classification.severity == QStringLiteral("warn")) {
        m_lastSummary = QStringLiteral("시스템 진단: 주의 메시지 있음 - %1").arg(classification.category);
    } else if (m_lastSummary.contains(QStringLiteral("아직 메시지 없음"))) {
        m_lastSummary = QStringLiteral("시스템 진단: 참고 메시지 있음");
    }

    emit diagnosticCaptured(classification.severity, classification.category, line);
}
