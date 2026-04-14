#include "ui/LogStatusWidget.h"

#include "core/ResumeManager.h"
#include "core/StorageManager.h"
#include "core/WebSessionManager.h"

#include <QComboBox>
#include <QFile>
#include <QBrush>
#include <QColor>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QPushButton>
#include <QSizePolicy>
#include <QSplitter>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTextEdit>
#include <QVBoxLayout>

namespace {
QString statusColor(const QString &status)
{
    if (status == QStringLiteral("done")) {
        return QStringLiteral("#1b7f3b");
    }
    if (status == QStringLiteral("running")) {
        return QStringLiteral("#0057b8");
    }
    if (status == QStringLiteral("retry_wait")) {
        return QStringLiteral("#b26a00");
    }
    if (status == QStringLiteral("failed")) {
        return QStringLiteral("#b42318");
    }
    if (status == QStringLiteral("queued")) {
        return QStringLiteral("#6b7280");
    }
    return QStringLiteral("#444444");
}

QString formatQueueSummary(const QMap<QString, int> &counts)
{
    const QStringList statuses = {
        QStringLiteral("queued"),
        QStringLiteral("running"),
        QStringLiteral("retry_wait"),
        QStringLiteral("done"),
        QStringLiteral("failed")
    };

    QStringList parts;
    for (const QString &status : statuses) {
        parts.append(QStringLiteral("<span style=\"color:%1;\"><b>%2</b>=%3</span>")
                         .arg(statusColor(status), status, QString::number(counts.value(status))));
    }
    return parts.join(QStringLiteral(" "));
}

void applyStatusStyle(QTableWidgetItem *item, const QString &status)
{
    if (item == nullptr) {
        return;
    }

    item->setForeground(QBrush(QColor(statusColor(status))));
    QFont font = item->font();
    font.setBold(true);
    item->setFont(font);
}

QString formatLogLine(const QByteArray &line)
{
    const QJsonDocument document = QJsonDocument::fromJson(line);
    if (!document.isObject()) {
        return QString::fromUtf8(line).trimmed();
    }

    const QJsonObject object = document.object();
    return QStringLiteral("[%1] [%2] [%3] %4")
        .arg(object.value(QStringLiteral("at")).toString(QStringLiteral("-")),
             object.value(QStringLiteral("source")).toString(QStringLiteral("-")),
             object.value(QStringLiteral("level")).toString(QStringLiteral("-")),
             object.value(QStringLiteral("message")).toString(QStringLiteral("-")));
}

QString eventSource(const QByteArray &line)
{
    const QJsonDocument document = QJsonDocument::fromJson(line);
    if (!document.isObject()) {
        return QString();
    }
    return document.object().value(QStringLiteral("source")).toString();
}

QString eventLevel(const QByteArray &line)
{
    const QJsonDocument document = QJsonDocument::fromJson(line);
    if (!document.isObject()) {
        return QString();
    }
    return document.object().value(QStringLiteral("level")).toString();
}
}

LogStatusWidget::LogStatusWidget(ResumeManager *resumeManager,
                                 WebSessionManager *webSessionManager,
                                 StorageManager *storageManager,
                                 QWidget *parent)
    : QWidget(parent)
    , m_resumeManager(resumeManager)
    , m_webSessionManager(webSessionManager)
    , m_storageManager(storageManager)
{
    m_checkpointLabel = new QLabel;
    m_resumePointLabel = new QLabel;
    m_stopReasonLabel = new QLabel;
    m_sessionStateLabel = new QLabel;
    m_totalQueueLabel = new QLabel;
    m_articleQueueLabel = new QLabel;
    m_commentQueueLabel = new QLabel;
    m_storageModeLabel = new QLabel;
    m_requestCountLabel = new QLabel(QStringLiteral("0"));
    m_errorCountLabel = new QLabel(QStringLiteral("0"));
    m_sourceFilter = new QComboBox;
    m_levelFilter = new QComboBox;
    m_lineLimitFilter = new QComboBox;
    m_searchEdit = new QLineEdit;
    m_refreshButton = new QPushButton(QStringLiteral("새로고침"));
    m_clearSearchButton = new QPushButton(QStringLiteral("검색 초기화"));
    m_clearRequestButton = new QPushButton(QStringLiteral("Clear"));
    m_clearErrorButton = new QPushButton(QStringLiteral("Clear"));
    m_jobTable = new QTableWidget(0, 5);
    m_requestLog = new QTextEdit;
    m_errorLog = new QTextEdit;
    m_resumePointLabel->setWordWrap(true);
    m_stopReasonLabel->setWordWrap(true);
    m_sessionStateLabel->setWordWrap(true);
    m_storageModeLabel->setWordWrap(true);
    m_totalQueueLabel->setWordWrap(true);
    m_articleQueueLabel->setWordWrap(true);
    m_commentQueueLabel->setWordWrap(true);
    m_resumePointLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_stopReasonLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_storageModeLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    m_sourceFilter->addItems({QStringLiteral("all"),
                              QStringLiteral("seed"),
                              QStringLiteral("article"),
                              QStringLiteral("comment")});
    m_levelFilter->addItems({QStringLiteral("all"),
                             QStringLiteral("info"),
                             QStringLiteral("error")});
    m_lineLimitFilter->addItem(QStringLiteral("최근 100줄"), 100);
    m_lineLimitFilter->addItem(QStringLiteral("최근 300줄"), 300);
    m_lineLimitFilter->addItem(QStringLiteral("최근 1000줄"), 1000);
    m_searchEdit->setPlaceholderText(QStringLiteral("entity_key / articleSn / commentSn / 메시지 검색"));

    m_jobTable->setHorizontalHeaderLabels({
        QStringLiteral("ID"),
        QStringLiteral("유형"),
        QStringLiteral("상태"),
        QStringLiteral("entity_key"),
        QStringLiteral("updated_at")
    });
    m_jobTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_jobTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_jobTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_jobTable->horizontalHeader()->setStretchLastSection(false);
    m_jobTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_jobTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_jobTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_jobTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_jobTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);

    m_requestLog->setReadOnly(true);
    m_errorLog->setReadOnly(true);
    m_requestLog->setPlainText(QStringLiteral("request_log.ndjson 연동 예정"));
    m_errorLog->setPlainText(QStringLiteral("오류 로그 연동 예정"));

    auto *metaGroup = new QGroupBox(QStringLiteral("상태"));
    auto *grid = new QGridLayout(metaGroup);
    grid->addWidget(new QLabel(QStringLiteral("마지막 checkpoint")), 0, 0);
    grid->addWidget(m_checkpointLabel, 0, 1);
    grid->addWidget(new QLabel(QStringLiteral("마지막 재개 지점")), 1, 0);
    grid->addWidget(m_resumePointLabel, 1, 1);
    grid->addWidget(new QLabel(QStringLiteral("최근 중단 원인")), 2, 0);
    grid->addWidget(m_stopReasonLabel, 2, 1);
    grid->addWidget(new QLabel(QStringLiteral("세션 상태")), 3, 0);
    grid->addWidget(m_sessionStateLabel, 3, 1);
    grid->addWidget(new QLabel(QStringLiteral("스토리지 모드")), 4, 0);
    grid->addWidget(m_storageModeLabel, 4, 1);

    auto *queueGroup = new QGroupBox(QStringLiteral("작업 큐"));
    auto *queueGrid = new QGridLayout(queueGroup);
    queueGrid->addWidget(new QLabel(QStringLiteral("전체")), 0, 0);
    queueGrid->addWidget(m_totalQueueLabel, 0, 1);
    queueGrid->addWidget(new QLabel(QStringLiteral("article")), 1, 0);
    queueGrid->addWidget(m_articleQueueLabel, 1, 1);
    queueGrid->addWidget(new QLabel(QStringLiteral("comment")), 2, 0);
    queueGrid->addWidget(m_commentQueueLabel, 2, 1);
    queueGrid->addWidget(new QLabel(QStringLiteral("request lines")), 3, 0);
    queueGrid->addWidget(m_requestCountLabel, 3, 1);
    queueGrid->addWidget(new QLabel(QStringLiteral("error lines")), 4, 0);
    queueGrid->addWidget(m_errorCountLabel, 4, 1);
    queueGrid->addWidget(m_jobTable, 5, 0, 1, 2);

    auto *logFilterGroup = new QGroupBox(QStringLiteral("로그 필터"));
    auto *logFilterGrid = new QGridLayout(logFilterGroup);
    logFilterGrid->addWidget(new QLabel(QStringLiteral("source")), 0, 0);
    logFilterGrid->addWidget(m_sourceFilter, 0, 1);
    logFilterGrid->addWidget(new QLabel(QStringLiteral("level")), 0, 2);
    logFilterGrid->addWidget(m_levelFilter, 0, 3);
    logFilterGrid->addWidget(new QLabel(QStringLiteral("표시 수")), 0, 4);
    logFilterGrid->addWidget(m_lineLimitFilter, 0, 5);
    logFilterGrid->addWidget(new QLabel(QStringLiteral("검색")), 1, 0);
    logFilterGrid->addWidget(m_searchEdit, 1, 1, 1, 3);
    logFilterGrid->addWidget(m_clearSearchButton, 1, 4);
    logFilterGrid->addWidget(m_refreshButton, 1, 5);

    auto *requestPane = new QWidget;
    auto *requestLayout = new QVBoxLayout(requestPane);
    requestLayout->setContentsMargins(0, 0, 0, 0);
    auto *requestHeader = new QHBoxLayout;
    requestHeader->addWidget(new QLabel(QStringLiteral("Request Log")));
    requestHeader->addStretch(1);
    requestHeader->addWidget(m_clearRequestButton);
    requestLayout->addLayout(requestHeader);
    requestLayout->addWidget(m_requestLog, 1);

    auto *errorPane = new QWidget;
    auto *errorLayout = new QVBoxLayout(errorPane);
    errorLayout->setContentsMargins(0, 0, 0, 0);
    auto *errorHeader = new QHBoxLayout;
    errorHeader->addWidget(new QLabel(QStringLiteral("Error Log")));
    errorHeader->addStretch(1);
    errorHeader->addWidget(m_clearErrorButton);
    errorLayout->addLayout(errorHeader);
    errorLayout->addWidget(m_errorLog, 1);

    auto *splitter = new QSplitter;
    splitter->addWidget(requestPane);
    splitter->addWidget(errorPane);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 1);

    auto *leftPane = new QWidget;
    auto *leftLayout = new QVBoxLayout(leftPane);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->addWidget(metaGroup);
    leftLayout->addWidget(queueGroup, 1);

    auto *rightPane = new QWidget;
    auto *rightLayout = new QVBoxLayout(rightPane);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->addWidget(logFilterGroup);
    rightLayout->addWidget(splitter, 1);

    auto *mainSplitter = new QSplitter(Qt::Horizontal);
    mainSplitter->addWidget(leftPane);
    mainSplitter->addWidget(rightPane);
    mainSplitter->setStretchFactor(0, 2);
    mainSplitter->setStretchFactor(1, 3);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(mainSplitter, 1);

    connect(m_resumeManager, &ResumeManager::stateChanged, this, &LogStatusWidget::updateStateLabels);
    connect(m_webSessionManager, &WebSessionManager::sessionStateChanged, this, &LogStatusWidget::updateStateLabels);
    connect(m_storageManager, &StorageManager::storageChanged, this, &LogStatusWidget::reloadLogFiles);
    connect(m_storageManager, &StorageManager::storageChanged, this, &LogStatusWidget::reloadJobQueue);
    connect(m_storageManager, &StorageManager::storageChanged, this, &LogStatusWidget::updateStateLabels);
    connect(m_sourceFilter, &QComboBox::currentTextChanged, this, &LogStatusWidget::reloadLogFiles);
    connect(m_levelFilter, &QComboBox::currentTextChanged, this, &LogStatusWidget::reloadLogFiles);
    connect(m_lineLimitFilter, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &LogStatusWidget::reloadLogFiles);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &LogStatusWidget::reloadLogFiles);
    connect(m_refreshButton, &QPushButton::clicked, this, &LogStatusWidget::reloadLogFiles);
    connect(m_refreshButton, &QPushButton::clicked, this, &LogStatusWidget::reloadJobQueue);
    connect(m_clearSearchButton, &QPushButton::clicked, this, &LogStatusWidget::clearSearch);
    connect(m_clearRequestButton, &QPushButton::clicked, this, &LogStatusWidget::clearRequestLogView);
    connect(m_clearErrorButton, &QPushButton::clicked, this, &LogStatusWidget::clearErrorLogView);

    updateStateLabels();
    reloadLogFiles();
    reloadJobQueue();
}

void LogStatusWidget::appendRequestLogLine(const QString &line)
{
    m_requestLog->append(line);
}

void LogStatusWidget::appendErrorLogLine(const QString &line)
{
    m_errorLog->append(line);
}

void LogStatusWidget::reloadLogFiles()
{
    const QString sourceFilter = m_sourceFilter->currentText();
    const QString levelFilter = m_levelFilter->currentText();
    const QString searchText = m_searchEdit->text().trimmed();
    const int limit = m_lineLimitFilter->currentData().toInt();

    QFile requestFile(m_storageManager->requestLogPath());
    int requestCount = 0;
    if (requestFile.open(QIODevice::ReadOnly)) {
        const QList<QByteArray> rawLines = requestFile.readAll().split('\n');
        QStringList lines;
        for (const QByteArray &rawLine : rawLines) {
            if (rawLine.trimmed().isEmpty()) {
                continue;
            }
            if (sourceFilter != QStringLiteral("all") && eventSource(rawLine) != sourceFilter) {
                continue;
            }
            if (levelFilter != QStringLiteral("all") && eventLevel(rawLine) != levelFilter) {
                continue;
            }
            const QString formattedLine = formatLogLine(rawLine);
            if (!searchText.isEmpty() && !formattedLine.contains(searchText, Qt::CaseInsensitive)) {
                continue;
            }
            lines.append(formattedLine);
        }
        requestCount = lines.size();
        if (limit > 0 && lines.size() > limit) {
            lines = lines.mid(lines.size() - limit);
        }
        m_requestLog->setPlainText(lines.join('\n'));
    } else {
        m_requestLog->setPlainText(QStringLiteral("request log 파일이 없습니다."));
    }

    QFile errorFile(m_storageManager->errorLogPath());
    int errorCount = 0;
    if (errorFile.open(QIODevice::ReadOnly)) {
        const QList<QByteArray> rawLines = errorFile.readAll().split('\n');
        QStringList lines;
        for (const QByteArray &rawLine : rawLines) {
            if (rawLine.trimmed().isEmpty()) {
                continue;
            }
            if (sourceFilter != QStringLiteral("all") && eventSource(rawLine) != sourceFilter) {
                continue;
            }
            if (levelFilter != QStringLiteral("all") && eventLevel(rawLine) != levelFilter) {
                continue;
            }
            const QString formattedLine = formatLogLine(rawLine);
            if (!searchText.isEmpty() && !formattedLine.contains(searchText, Qt::CaseInsensitive)) {
                continue;
            }
            lines.append(formattedLine);
        }
        errorCount = lines.size();
        if (limit > 0 && lines.size() > limit) {
            lines = lines.mid(lines.size() - limit);
        }
        m_errorLog->setPlainText(lines.join('\n'));
    } else {
        m_errorLog->setPlainText(QStringLiteral("error log 파일이 없습니다."));
    }

    m_requestCountLabel->setText(QStringLiteral("%1").arg(requestCount));
    m_errorCountLabel->setText(QStringLiteral("%1").arg(errorCount));
}

void LogStatusWidget::reloadJobQueue()
{
    const QList<JobStatusCountRecord> counts = m_storageManager->jobStatusCounts();
    QMap<QString, int> totalCounts;
    QMap<QString, int> articleCounts;
    QMap<QString, int> commentCounts;

    for (const JobStatusCountRecord &record : counts) {
        totalCounts[record.status] += record.count;
        if (record.jobType == QStringLiteral("article")) {
            articleCounts[record.status] += record.count;
        } else if (record.jobType == QStringLiteral("comment")) {
            commentCounts[record.status] += record.count;
        }
    }

    m_totalQueueLabel->setText(formatQueueSummary(totalCounts));
    m_articleQueueLabel->setText(formatQueueSummary(articleCounts));
    m_commentQueueLabel->setText(formatQueueSummary(commentCounts));

    const QList<JobQueueRecord> jobs = m_storageManager->recentJobs(100, false);
    m_jobTable->setRowCount(0);
    for (int row = 0; row < jobs.size(); ++row) {
        const JobQueueRecord &job = jobs.at(row);
        m_jobTable->insertRow(row);
        m_jobTable->setItem(row, 0, new QTableWidgetItem(QString::number(job.jobId)));
        m_jobTable->setItem(row, 1, new QTableWidgetItem(job.jobType));
        auto *statusItem = new QTableWidgetItem(job.status);
        applyStatusStyle(statusItem, job.status);
        m_jobTable->setItem(row, 2, statusItem);
        m_jobTable->setItem(row, 3, new QTableWidgetItem(job.entityKey));
        m_jobTable->setItem(row, 4, new QTableWidgetItem(job.updatedAt.isValid()
                                                              ? job.updatedAt.toString(Qt::ISODate)
                                                              : QStringLiteral("-")));
    }
}

void LogStatusWidget::updateStateLabels()
{
    const ResumeState resumeState = m_resumeManager->state();
    m_checkpointLabel->setText(resumeState.lastCheckpointAt.isValid()
                                   ? resumeState.lastCheckpointAt.toString(Qt::ISODate)
                                   : QStringLiteral("-"));
    m_resumePointLabel->setText(resumeState.resumeSummary);
    m_stopReasonLabel->setText(resumeState.lastStopReason);
    m_sessionStateLabel->setText(m_webSessionManager->stateSummary());
    m_storageModeLabel->setText(m_storageManager->storageModeSummary());
}

void LogStatusWidget::clearSearch()
{
    m_searchEdit->clear();
}

void LogStatusWidget::clearRequestLogView()
{
    if (m_storageManager->clearRequestLog()) {
        m_requestLog->clear();
        reloadLogFiles();
    }
}

void LogStatusWidget::clearErrorLogView()
{
    if (m_storageManager->clearErrorLog()) {
        m_errorLog->clear();
        reloadLogFiles();
    }
}
