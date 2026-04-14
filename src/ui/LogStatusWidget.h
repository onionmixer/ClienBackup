#pragma once

#include <QWidget>

class QLabel;
class QComboBox;
class QLineEdit;
class QTableWidget;
class QTextEdit;
class QPushButton;
class ResumeManager;
class WebSessionManager;
class StorageManager;

class LogStatusWidget : public QWidget
{
    Q_OBJECT

public:
    explicit LogStatusWidget(ResumeManager *resumeManager,
                             WebSessionManager *webSessionManager,
                             StorageManager *storageManager,
                             QWidget *parent = nullptr);

public slots:
    void appendRequestLogLine(const QString &line);
    void appendErrorLogLine(const QString &line);
    void reloadLogFiles();
    void reloadJobQueue();

private slots:
    void updateStateLabels();
    void clearSearch();
    void clearRequestLogView();
    void clearErrorLogView();

private:
    ResumeManager *m_resumeManager;
    WebSessionManager *m_webSessionManager;
    StorageManager *m_storageManager;

    QLabel *m_checkpointLabel;
    QLabel *m_resumePointLabel;
    QLabel *m_stopReasonLabel;
    QLabel *m_sessionStateLabel;
    QLabel *m_totalQueueLabel;
    QLabel *m_articleQueueLabel;
    QLabel *m_commentQueueLabel;
    QLabel *m_storageModeLabel;
    QLabel *m_requestCountLabel;
    QLabel *m_errorCountLabel;
    QComboBox *m_sourceFilter;
    QComboBox *m_levelFilter;
    QComboBox *m_lineLimitFilter;
    QLineEdit *m_searchEdit;
    QPushButton *m_refreshButton;
    QPushButton *m_clearSearchButton;
    QPushButton *m_clearRequestButton;
    QPushButton *m_clearErrorButton;
    QTableWidget *m_jobTable;
    QTextEdit *m_requestLog;
    QTextEdit *m_errorLog;
};
