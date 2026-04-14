#pragma once

#include <QObject>
#include <QString>

class QSocketNotifier;

class StderrCapture : public QObject
{
    Q_OBJECT

public:
    explicit StderrCapture(QObject *parent = nullptr);
    ~StderrCapture() override;

    bool isInstalled() const;
    QString lastSummary() const;

signals:
    void diagnosticCaptured(const QString &severity,
                            const QString &category,
                            const QString &message);

private slots:
    void handleReadyRead();

private:
    void install();
    void restore();
    void processChunk(const QByteArray &chunk);
    void processLine(const QString &line);

    QSocketNotifier *m_notifier = nullptr;
    QByteArray m_buffer;
    QString m_lastSummary = QStringLiteral("시스템 진단: 아직 메시지 없음");
    bool m_installed = false;
    int m_pipeReadFd = -1;
    int m_pipeWriteFd = -1;
    int m_originalStderrFd = -1;
};
