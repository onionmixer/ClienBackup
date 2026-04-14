#include "ui/BackupBrowseWidget.h"

#include "core/BackupStateResolver.h"
#include "core/StorageManager.h"

#include <QBrush>
#include <QColor>
#include <QComboBox>
#include <QDesktopServices>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSplitter>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTextBrowser>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace {
QString safeText(const QString &value)
{
    return value.isEmpty() ? QStringLiteral("-") : value;
}

QString htmlEscaped(const QString &value)
{
    return safeText(value).toHtmlEscaped();
}

QString statusColor(const QString &status)
{
    if (status == QStringLiteral("backed_up") || status == QStringLiteral("done")) {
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
    if (status == QStringLiteral("queued") || status == QStringLiteral("seeded")) {
        return QStringLiteral("#6b7280");
    }
    if (status == QStringLiteral("tombstone")) {
        return QStringLiteral("#7a4b00");
    }
    return QStringLiteral("#444444");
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

QString statusBadgeHtml(const QString &status)
{
    return QStringLiteral(
               "<span style=\"display:inline-block; padding:2px 8px; border-radius:10px; "
               "background:%1; color:white; font-weight:600;\">%2</span>")
        .arg(statusColor(status), htmlEscaped(status));
}

QString boolBadgeHtml(bool value, const QString &trueText, const QString &falseText)
{
    return value ? statusBadgeHtml(trueText) : statusBadgeHtml(falseText);
}

QString fileLinkHtml(const QString &path)
{
    if (path.isEmpty()) {
        return QStringLiteral("-");
    }
    return QStringLiteral("<a href=\"file://%1\">%2</a>")
        .arg(path.toHtmlEscaped(), path.toHtmlEscaped());
}

QString urlLinkHtml(const QString &url)
{
    if (url.isEmpty()) {
        return QStringLiteral("-");
    }
    return QStringLiteral("<a href=\"%1\">%2</a>")
        .arg(url.toHtmlEscaped(), url.toHtmlEscaped());
}
}

BackupBrowseWidget::BackupBrowseWidget(StorageManager *storageManager, QWidget *parent)
    : QWidget(parent)
    , m_storageManager(storageManager)
{
    m_typeFilter = new QComboBox;
    m_typeFilter->addItems({QStringLiteral("all"), QStringLiteral("article"), QStringLiteral("comment")});
    m_statusFilter = new QComboBox;
    m_statusFilter->addItems({QStringLiteral("all"),
                              QStringLiteral("queued"),
                              QStringLiteral("running"),
                              QStringLiteral("retry_wait"),
                              QStringLiteral("partial"),
                              QStringLiteral("done"),
                              QStringLiteral("failed"),
                              QStringLiteral("tombstone")});
    m_sortFilter = new QComboBox;
    m_sortFilter->addItem(QStringLiteral("작성일시 내림차순"), QStringLiteral("created_desc"));
    m_sortFilter->addItem(QStringLiteral("작성일시 오름차순"), QStringLiteral("created_asc"));
    m_sortFilter->addItem(QStringLiteral("최근 작업시각"), QStringLiteral("updated_desc"));
    m_sortFilter->addItem(QStringLiteral("작업상태"), QStringLiteral("status"));
    m_revisionFilter = new QComboBox;
    m_revisionFilter->setMinimumContentsLength(8);
    m_searchEdit = new QLineEdit;
    m_searchEdit->setPlaceholderText(QStringLiteral("제목 / articleSn / commentSn 검색"));
    m_resultSummaryLabel = new QLabel(QStringLiteral("0건"));
    m_openJsonButton = new QPushButton(QStringLiteral("JSON 열기"));
    m_openHtmlButton = new QPushButton(QStringLiteral("HTML 열기"));
    m_openFolderButton = new QPushButton(QStringLiteral("폴더 열기"));
    m_openSourceButton = new QPushButton(QStringLiteral("원본 열기"));
    m_reloadTimer = new QTimer(this);
    m_reloadTimer->setSingleShot(true);
    m_reloadTimer->setInterval(200);

    auto *toolbarRow1 = new QHBoxLayout;
    toolbarRow1->addWidget(new QLabel(QStringLiteral("유형")));
    toolbarRow1->addWidget(m_typeFilter);
    toolbarRow1->addWidget(new QLabel(QStringLiteral("작업상태")));
    toolbarRow1->addWidget(m_statusFilter);
    toolbarRow1->addWidget(new QLabel(QStringLiteral("정렬")));
    toolbarRow1->addWidget(m_sortFilter);
    toolbarRow1->addWidget(new QLabel(QStringLiteral("Revision")));
    toolbarRow1->addWidget(m_revisionFilter);
    toolbarRow1->addStretch(1);

    auto *toolbarRow2 = new QHBoxLayout;
    toolbarRow2->addWidget(new QLabel(QStringLiteral("검색")));
    toolbarRow2->addWidget(m_searchEdit, 1);
    toolbarRow2->addWidget(m_resultSummaryLabel);
    toolbarRow2->addWidget(m_openJsonButton);
    toolbarRow2->addWidget(m_openHtmlButton);
    toolbarRow2->addWidget(m_openFolderButton);
    toolbarRow2->addWidget(m_openSourceButton);

    m_table = new QTableWidget(0, 9);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("유형"),
        QStringLiteral("board"),
        QStringLiteral("제목/미리보기"),
        QStringLiteral("작성자"),
        QStringLiteral("작성일시"),
        QStringLiteral("수집시각"),
        QStringLiteral("백업상태"),
        QStringLiteral("작업상태"),
        QStringLiteral("revision")
    });
    m_table->horizontalHeader()->setStretchLastSection(false);
    m_table->horizontalHeader()->setMinimumSectionSize(60);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_table->horizontalHeader()->resizeSection(0, 80);
    m_table->horizontalHeader()->resizeSection(1, 80);
    m_table->horizontalHeader()->resizeSection(2, 360);
    m_table->horizontalHeader()->resizeSection(3, 120);
    m_table->horizontalHeader()->resizeSection(4, 150);
    m_table->horizontalHeader()->resizeSection(5, 150);
    m_table->horizontalHeader()->resizeSection(6, 180);
    m_table->horizontalHeader()->resizeSection(7, 180);
    m_table->horizontalHeader()->resizeSection(8, 90);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setAlternatingRowColors(true);
    m_table->horizontalHeader()->setSortIndicatorShown(true);
    m_table->horizontalHeader()->setSectionsClickable(true);
    m_table->setSortingEnabled(false);

    m_detailView = new QTextBrowser;
    m_detailView->setOpenExternalLinks(true);
    m_detailView->setPlainText(QStringLiteral("백업 항목이 없습니다."));
    m_previewView = new QTextBrowser;
    m_previewView->setOpenExternalLinks(true);
    m_previewView->setHtml(QStringLiteral("<p>Preview unavailable.</p>"));

    auto *rightSplitter = new QSplitter(Qt::Vertical);
    rightSplitter->addWidget(m_detailView);
    rightSplitter->addWidget(m_previewView);
    rightSplitter->setStretchFactor(0, 1);
    rightSplitter->setStretchFactor(1, 2);

    auto *splitter = new QSplitter;
    splitter->addWidget(m_table);
    splitter->addWidget(rightSplitter);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 1);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(toolbarRow1);
    layout->addLayout(toolbarRow2);
    layout->addWidget(splitter, 1);

    connect(m_typeFilter, &QComboBox::currentTextChanged, this, &BackupBrowseWidget::reload);
    connect(m_statusFilter, &QComboBox::currentTextChanged, this, &BackupBrowseWidget::reload);
    connect(m_sortFilter, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &BackupBrowseWidget::reload);
    connect(m_revisionFilter, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &BackupBrowseWidget::changeRevision);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &BackupBrowseWidget::reload);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &BackupBrowseWidget::showCurrentRecord);
    connect(m_table->horizontalHeader(), &QHeaderView::sectionClicked, this, &BackupBrowseWidget::handleHeaderSectionClicked);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int, int) {
        showCurrentRecord();
    });
    connect(m_openJsonButton, &QPushButton::clicked, this, &BackupBrowseWidget::openLocalJson);
    connect(m_openHtmlButton, &QPushButton::clicked, this, &BackupBrowseWidget::openLocalHtml);
    connect(m_openFolderButton, &QPushButton::clicked, this, &BackupBrowseWidget::openContainingFolder);
    connect(m_openSourceButton, &QPushButton::clicked, this, &BackupBrowseWidget::openSourceUrl);
    connect(m_reloadTimer, &QTimer::timeout, this, &BackupBrowseWidget::reload);
    connect(m_storageManager, &StorageManager::browseDataChanged, this, &BackupBrowseWidget::scheduleReload);

    reload();
}

void BackupBrowseWidget::reload()
{
    populateTable();
}

void BackupBrowseWidget::scheduleReload()
{
    m_reloadTimer->start();
}

void BackupBrowseWidget::handleHeaderSectionClicked(int section)
{
    if (m_headerSortColumn == section) {
        m_headerSortOrder = (m_headerSortOrder == Qt::AscendingOrder)
            ? Qt::DescendingOrder
            : Qt::AscendingOrder;
    } else {
        m_headerSortColumn = section;
        if (section == 4 || section == 5 || section == 8) {
            m_headerSortOrder = Qt::DescendingOrder;
        } else {
            m_headerSortOrder = Qt::AscendingOrder;
        }
    }

    const QString previousRecordKey = m_currentRecordKey;
    const int previousRevisionNo = m_currentRevisionNo;
    const int previousScrollValue = m_table->verticalScrollBar() != nullptr
        ? m_table->verticalScrollBar()->value()
        : 0;

    {
        QSignalBlocker blocker(m_table);
        m_table->setSortingEnabled(true);
        m_table->sortItems(m_headerSortColumn, m_headerSortOrder);
        m_table->horizontalHeader()->setSortIndicator(m_headerSortColumn, m_headerSortOrder);
    }

    int selectedRow = -1;
    for (int row = 0; row < m_table->rowCount(); ++row) {
        QTableWidgetItem *item = m_table->item(row, 0);
        if (item != nullptr && item->data(Qt::UserRole).toString() == previousRecordKey) {
            selectedRow = row;
            break;
        }
    }
    if (selectedRow < 0 && m_table->rowCount() > 0) {
        selectedRow = 0;
    }
    if (selectedRow >= 0) {
        m_table->selectRow(selectedRow);
        if (m_table->verticalScrollBar() != nullptr) {
            m_table->verticalScrollBar()->setValue(previousScrollValue);
        }
        if (!previousRecordKey.isEmpty()) {
            m_currentRevisionNo = previousRevisionNo;
        }
        showCurrentRecord();
    }
}

void BackupBrowseWidget::showCurrentRecord()
{
    const QList<QTableWidgetItem *> selected = m_table->selectedItems();
    if (selected.isEmpty()) {
        return;
    }

    const int row = selected.first()->row();
    QTableWidgetItem *keyItem = m_table->item(row, 0);
    if (keyItem == nullptr) {
        return;
    }

    showRecordDetail(keyItem->data(Qt::UserRole).toString());
}

void BackupBrowseWidget::populateTable()
{
    const QString previousRecordKey = m_currentRecordKey;
    const int previousRevisionNo = m_currentRevisionNo;
    const int previousScrollValue = m_table->verticalScrollBar() != nullptr
        ? m_table->verticalScrollBar()->value()
        : 0;

    const QList<BrowseRecord> rows = m_storageManager->browseRecords(m_typeFilter->currentText(),
                                                                     m_searchEdit->text(),
                                                                     m_statusFilter->currentText(),
                                                                     m_sortFilter->currentData().toString());
    int articleCount = 0;
    int commentCount = 0;
    for (const BrowseRecord &row : rows) {
        if (row.entityType == QStringLiteral("article")) {
            ++articleCount;
        } else if (row.entityType == QStringLiteral("comment")) {
            ++commentCount;
        }
    }
    m_resultSummaryLabel->setText(QStringLiteral("총 %1건 | article %2 | comment %3")
                                      .arg(rows.size())
                                      .arg(articleCount)
                                      .arg(commentCount));

    m_table->setSortingEnabled(false);
    m_table->setRowCount(0);
    int selectedRow = -1;
    for (int i = 0; i < rows.size(); ++i) {
        const BrowseRecord &row = rows.at(i);
        m_table->insertRow(i);

        auto *typeItem = new QTableWidgetItem(row.entityType);
        typeItem->setData(Qt::UserRole, row.recordKey);
        m_table->setItem(i, 0, typeItem);
        m_table->setItem(i, 1, new QTableWidgetItem(safeText(row.boardCd)));
        m_table->setItem(i, 2, new QTableWidgetItem(safeText(row.title)));
        m_table->setItem(i, 3, new QTableWidgetItem(safeText(row.authorDisplay)));
        m_table->setItem(i, 4, new QTableWidgetItem(safeText(row.timestampText)));
        m_table->setItem(i, 5, new QTableWidgetItem(row.fetchedAt.isValid() ? row.fetchedAt.toString(Qt::ISODate) : QStringLiteral("-")));
        auto *backupStatusItem = new QTableWidgetItem(BackupStateResolver::expandedBackupStatusText(row));
        applyStatusStyle(backupStatusItem, BackupStateResolver::effectiveBackupStatus(row));
        m_table->setItem(i, 6, backupStatusItem);
        auto *jobStatusItem = new QTableWidgetItem(BackupStateResolver::expandedJobStatusText(row));
        applyStatusStyle(jobStatusItem, BackupStateResolver::effectiveJobStatus(row));
        m_table->setItem(i, 7, jobStatusItem);
        m_table->setItem(i, 8, new QTableWidgetItem(row.currentRevisionNo > 0
                                                        ? QStringLiteral("rev_%1").arg(row.currentRevisionNo, 4, 10, QChar('0'))
                                                        : QStringLiteral("-")));

        if (!previousRecordKey.isEmpty() && row.recordKey == previousRecordKey) {
            selectedRow = i;
        }
    }

    if (rows.isEmpty()) {
        m_detailView->setPlainText(QStringLiteral("백업 항목이 없습니다."));
        m_previewView->setHtml(QStringLiteral("<p>백업 항목이 없습니다.</p>"));
        m_revisionFilter->clear();
        m_currentRecordKey.clear();
        m_currentRevisionNo = 0;
        m_openJsonButton->setEnabled(false);
        m_openHtmlButton->setEnabled(false);
        m_openFolderButton->setEnabled(false);
        m_openSourceButton->setEnabled(false);
        return;
    }

    if (m_headerSortColumn >= 0) {
        m_table->setSortingEnabled(true);
        m_table->sortItems(m_headerSortColumn, m_headerSortOrder);
        m_table->horizontalHeader()->setSortIndicator(m_headerSortColumn, m_headerSortOrder);
        selectedRow = -1;
        for (int row = 0; row < m_table->rowCount(); ++row) {
            QTableWidgetItem *item = m_table->item(row, 0);
            if (item != nullptr && item->data(Qt::UserRole).toString() == previousRecordKey) {
                selectedRow = row;
                break;
            }
        }
    } else {
        m_table->horizontalHeader()->setSortIndicator(-1, Qt::AscendingOrder);
    }

    if (selectedRow < 0) {
        selectedRow = 0;
    }
    m_table->selectRow(selectedRow);
    if (m_table->verticalScrollBar() != nullptr) {
        m_table->verticalScrollBar()->setValue(previousScrollValue);
    }

    QTableWidgetItem *selectedKeyItem = m_table->item(selectedRow, 0);
    const QString selectedRecordKey = selectedKeyItem != nullptr
        ? selectedKeyItem->data(Qt::UserRole).toString()
        : QString();
    if (!previousRecordKey.isEmpty() && selectedRecordKey == previousRecordKey) {
        m_currentRevisionNo = previousRevisionNo;
    }
    showRecordDetail(selectedRecordKey);
}

void BackupBrowseWidget::showRecordDetail(const QString &recordKey)
{
    const QList<int> revisions = m_storageManager->revisionNumbers(recordKey);
    const bool sameRecord = (m_currentRecordKey == recordKey);
    m_currentRecordKey = recordKey;

    m_revisionFilter->blockSignals(true);
    m_revisionFilter->clear();
    m_revisionFilter->addItem(QStringLiteral("latest"), 0);
    for (const int revision : revisions) {
        m_revisionFilter->addItem(QStringLiteral("rev_%1").arg(revision, 4, 10, QChar('0')), revision);
    }

    int selectedIndex = 0;
    if (sameRecord && m_currentRevisionNo > 0) {
        selectedIndex = m_revisionFilter->findData(m_currentRevisionNo);
        if (selectedIndex < 0) {
            selectedIndex = 0;
        }
    }
    m_revisionFilter->setCurrentIndex(selectedIndex);
    m_revisionFilter->blockSignals(false);
    m_currentRevisionNo = m_revisionFilter->currentData().toInt();

    const BrowseRecord row = m_storageManager->browseRecord(recordKey, m_currentRevisionNo);
    if (row.recordKey.isEmpty()) {
        m_detailView->setPlainText(QStringLiteral("선택 항목을 불러오지 못했습니다."));
        m_previewView->setHtml(QStringLiteral("<p>선택 항목을 불러오지 못했습니다.</p>"));
        m_currentRevisionNo = 0;
        return;
    }
    m_currentRevisionNo = row.currentRevisionNo;
    updateDetailViews(row);
}

void BackupBrowseWidget::changeRevision()
{
    if (m_currentRecordKey.isEmpty()) {
        return;
    }

    m_currentRevisionNo = m_revisionFilter->currentData().toInt();
    const BrowseRecord row = m_storageManager->browseRecord(m_currentRecordKey, m_currentRevisionNo);
    if (row.recordKey.isEmpty()) {
        return;
    }
    m_currentRevisionNo = row.currentRevisionNo;
    updateDetailViews(row);
}

void BackupBrowseWidget::openLocalJson()
{
    if (m_currentRecordKey.isEmpty()) {
        return;
    }

    const BrowseRecord row = m_storageManager->browseRecord(m_currentRecordKey, m_currentRevisionNo);
    if (row.localJsonPath.isEmpty()) {
        return;
    }

    QDesktopServices::openUrl(QUrl::fromLocalFile(row.localJsonPath));
}

void BackupBrowseWidget::openLocalHtml()
{
    if (m_currentRecordKey.isEmpty()) {
        return;
    }

    const BrowseRecord row = m_storageManager->browseRecord(m_currentRecordKey, m_currentRevisionNo);
    if (row.localHtmlPath.isEmpty()) {
        return;
    }

    QDesktopServices::openUrl(QUrl::fromLocalFile(row.localHtmlPath));
}

void BackupBrowseWidget::openContainingFolder()
{
    if (m_currentRecordKey.isEmpty()) {
        return;
    }

    const BrowseRecord row = m_storageManager->browseRecord(m_currentRecordKey, m_currentRevisionNo);
    const QString path = !row.localHtmlPath.isEmpty() ? row.localHtmlPath : row.localJsonPath;
    if (path.isEmpty()) {
        return;
    }

    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
}

void BackupBrowseWidget::openSourceUrl()
{
    if (m_currentRecordKey.isEmpty()) {
        return;
    }

    const BrowseRecord row = m_storageManager->browseRecord(m_currentRecordKey, m_currentRevisionNo);
    const QString url = !row.sourceUrl.isEmpty() ? row.sourceUrl : row.canonicalUrl;
    if (url.isEmpty()) {
        return;
    }

    QDesktopServices::openUrl(QUrl(url));
}

void BackupBrowseWidget::updateDetailViews(const BrowseRecord &row)
{
    m_openJsonButton->setEnabled(!row.localJsonPath.isEmpty());
    m_openHtmlButton->setEnabled(!row.localHtmlPath.isEmpty());
    m_openFolderButton->setEnabled(!row.localJsonPath.isEmpty() || !row.localHtmlPath.isEmpty());
    m_openSourceButton->setEnabled(!row.sourceUrl.isEmpty() || !row.canonicalUrl.isEmpty());

    const QString detailHtml = QStringLiteral(
        "<html><body style=\"font-family:'Noto Sans CJK KR','Malgun Gothic',sans-serif; font-size:13px;\">"
        "<h3 style=\"margin:0 0 8px 0;\">%1</h3>"
        "<p style=\"margin:0 0 10px 0; color:#555;\">%2</p>"
        "<p style=\"margin:0 0 12px 0;\">%3&nbsp;%4&nbsp;%5&nbsp;%6</p>"
        "<table cellspacing=\"0\" cellpadding=\"4\" style=\"width:100%%; border-collapse:collapse;\">"
        "<tr><td><b>유형</b></td><td>%7</td><td><b>board</b></td><td>%8</td></tr>"
        "<tr><td><b>작성자</b></td><td>%9</td><td><b>article_sn</b></td><td>%10</td></tr>"
        "<tr><td><b>comment_sn</b></td><td>%11</td><td><b>작성일시</b></td><td>%12</td></tr>"
        "<tr><td><b>수집시각</b></td><td>%13</td><td><b>작업갱신시각</b></td><td>%14</td></tr>"
        "<tr><td><b>parser</b></td><td>%15</td><td><b>revision</b></td><td>%16 / latest %17</td></tr>"
        "<tr><td><b>image_count</b></td><td>%18</td><td><b>media_count</b></td><td>%19</td></tr>"
        "<tr><td><b>article 단계</b></td><td>%20</td><td><b>comment thread 단계</b></td><td>%21</td></tr>"
        "<tr><td><b>페이지</b></td><td>%22 / %23</td><td><b>record_key</b></td><td>%24</td></tr>"
        "<tr><td><b>원본 URL</b></td><td colspan=\"3\">%25</td></tr>"
        "<tr><td><b>canonical URL</b></td><td colspan=\"3\">%26</td></tr>"
        "<tr><td><b>local_json</b></td><td colspan=\"3\">%27</td></tr>"
        "<tr><td><b>local_html</b></td><td colspan=\"3\">%28</td></tr>"
        "</table>"
        "<div style=\"margin-top:12px; padding:10px; background:#f7f7f7; border:1px solid #e5e5e5; border-radius:8px;\">"
        "<b>텍스트 미리보기</b><br><span style=\"white-space:pre-wrap;\">%29</span>"
        "</div>"
        "</body></html>")
                                   .arg(htmlEscaped(row.title),
                                        htmlEscaped(row.entityType == QStringLiteral("comment")
                                                        ? QStringLiteral("댓글 백업 항목")
                                                        : QStringLiteral("게시글 백업 항목")),
                                        statusBadgeHtml(BackupStateResolver::effectiveBackupStatus(row)),
                                        statusBadgeHtml(BackupStateResolver::effectiveJobStatus(row)),
                                        boolBadgeHtml(row.tombstone, QStringLiteral("tombstone"), QStringLiteral("normal")),
                                        boolBadgeHtml(row.missingHref, QStringLiteral("missing_href"), QStringLiteral("href_ok")),
                                        htmlEscaped(row.entityType),
                                        htmlEscaped(row.boardCd),
                                        htmlEscaped(row.authorDisplay),
                                        htmlEscaped(row.articleSn),
                                        htmlEscaped(row.commentSn),
                                        htmlEscaped(row.timestampText),
                                        htmlEscaped(row.fetchedAt.isValid() ? row.fetchedAt.toString(Qt::ISODate) : QStringLiteral("-")),
                                        htmlEscaped(row.jobUpdatedAt.isValid() ? row.jobUpdatedAt.toString(Qt::ISODate) : QStringLiteral("-")),
                                        htmlEscaped(row.parserVersion),
                                        QString::number(row.currentRevisionNo),
                                        QString::number(row.latestRevisionNo),
                                        QString::number(row.imageCount),
                                        QString::number(row.mediaCount),
                                        statusBadgeHtml(row.articleJobStatus),
                                        statusBadgeHtml(row.commentThreadJobStatus),
                                        htmlEscaped(row.pageType),
                                        QString::number(row.pageNo),
                                        htmlEscaped(row.recordKey),
                                        urlLinkHtml(row.sourceUrl),
                                        urlLinkHtml(row.canonicalUrl),
                                        fileLinkHtml(row.localJsonPath),
                                        fileLinkHtml(row.localHtmlPath),
                                        htmlEscaped(row.bodyText));
    m_detailView->setHtml(detailHtml);

    QFile htmlFile(row.localHtmlPath);
    if (!row.localHtmlPath.isEmpty() && htmlFile.open(QIODevice::ReadOnly)) {
        m_previewView->setHtml(QString::fromUtf8(htmlFile.readAll()));
        return;
    }

    const QString fallbackHtml = QStringLiteral(
        "<html><body><h3>%1</h3><pre style=\"white-space: pre-wrap; font-family: monospace;\">%2</pre></body></html>")
                                     .arg(safeText(row.title).toHtmlEscaped(),
                                          safeText(row.bodyText).toHtmlEscaped());
    m_previewView->setHtml(fallbackHtml);
}
