#include "ui/BackupBrowseWidget.h"

#include "core/BackupStateResolver.h"
#include "core/StorageManager.h"

#include <QBrush>
#include <QColor>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileInfo>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace {
QString safeText(const QString &value)
{
    return value.trimmed().isEmpty() ? QStringLiteral("-") : value;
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

QString previewText(const BrowseRecord &row)
{
    QString text = row.bodyText.trimmed();
    if (text.isEmpty()) {
        text = row.title.trimmed();
    }
    text.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
    if (text.size() > 120) {
        text = text.left(117) + QStringLiteral("...");
    }
    return safeText(text);
}

QString extractHtmlBody(const QString &html)
{
    QRegularExpression pattern(QStringLiteral("<body[^>]*>(.*)</body>"));
    pattern.setPatternOptions(QRegularExpression::CaseInsensitiveOption
                              | QRegularExpression::DotMatchesEverythingOption);
    const QRegularExpressionMatch match = pattern.match(html);
    return match.hasMatch() ? match.captured(1) : html;
}

QString commentSummaryText(const QList<BrowseRecord> &rows)
{
    if (rows.isEmpty()) {
        return QStringLiteral("선택 글의 댓글이 없습니다.");
    }

    int doneCount = 0;
    int failedCount = 0;
    int partialCount = 0;
    int tombstoneCount = 0;
    for (const BrowseRecord &row : rows) {
        const QString status = BackupStateResolver::effectiveJobStatus(row);
        if (status == QStringLiteral("done")) {
            ++doneCount;
        } else if (status == QStringLiteral("failed")) {
            ++failedCount;
        } else if (status == QStringLiteral("partial")) {
            ++partialCount;
        } else if (status == QStringLiteral("tombstone")) {
            ++tombstoneCount;
        }
    }

    return QStringLiteral("댓글 %1건 | done %2 | failed %3 | partial %4 | tombstone %5 | 더블클릭: 상세")
        .arg(rows.size())
        .arg(doneCount)
        .arg(failedCount)
        .arg(partialCount)
        .arg(tombstoneCount);
}

struct CommentDetailDocument {
    QString html;
    QUrl baseUrl;
};

CommentDetailDocument buildCommentDetailDocument(const BrowseRecord &row)
{
    CommentDetailDocument document;
    QString previewHtml = QStringLiteral("<div style=\"white-space:pre-wrap;\">%1</div>")
                              .arg(htmlEscaped(row.bodyText));

    QFile htmlFile(row.localHtmlPath);
    if (!row.localHtmlPath.isEmpty() && htmlFile.open(QIODevice::ReadOnly)) {
        const QString rawHtml = QString::fromUtf8(htmlFile.readAll());
        previewHtml = extractHtmlBody(rawHtml);
        document.baseUrl = QUrl::fromLocalFile(QFileInfo(row.localHtmlPath).absolutePath() + QStringLiteral("/"));
    }

    document.html = QStringLiteral(
        "<html><body style=\"font-family:'Noto Sans CJK KR','Malgun Gothic',sans-serif; font-size:13px;\">"
        "<h3 style=\"margin:0 0 8px 0;\">comment %1</h3>"
        "<p style=\"margin:0 0 10px 0; color:#555;\">선택 글의 최신 댓글 백업 기준</p>"
        "<p style=\"margin:0 0 12px 0;\">%2&nbsp;%3&nbsp;%4</p>"
        "<table cellspacing=\"0\" cellpadding=\"4\" style=\"width:100%%; border-collapse:collapse;\">"
        "<tr><td><b>작성자</b></td><td>%5</td><td><b>작성일시</b></td><td>%6</td></tr>"
        "<tr><td><b>article_sn</b></td><td>%7</td><td><b>comment_sn</b></td><td>%1</td></tr>"
        "<tr><td><b>수집시각</b></td><td>%8</td><td><b>revision</b></td><td>%9 / latest %10</td></tr>"
        "<tr><td><b>backup 상태</b></td><td>%11</td><td><b>job 상태</b></td><td>%12</td></tr>"
        "<tr><td><b>image_count</b></td><td>%13</td><td><b>media_count</b></td><td>%14</td></tr>"
        "<tr><td><b>원본 URL</b></td><td colspan=\"3\">%15</td></tr>"
        "<tr><td><b>canonical URL</b></td><td colspan=\"3\">%16</td></tr>"
        "<tr><td><b>local_json</b></td><td colspan=\"3\">%17</td></tr>"
        "<tr><td><b>local_html</b></td><td colspan=\"3\">%18</td></tr>"
        "</table>"
        "<div style=\"margin-top:12px; padding:10px; background:#f7f7f7; border:1px solid #e5e5e5; border-radius:8px;\">"
        "<b>댓글 내용</b><div style=\"margin-top:8px;\">%19</div>"
        "</div>"
        "</body></html>")
                        .arg(htmlEscaped(row.commentSn),
                             boolBadgeHtml(row.tombstone, QStringLiteral("tombstone"), QStringLiteral("normal")),
                             boolBadgeHtml(row.missingHref, QStringLiteral("missing_href"), QStringLiteral("href_ok")),
                             statusBadgeHtml(BackupStateResolver::effectiveJobStatus(row)),
                             htmlEscaped(row.authorDisplay),
                             htmlEscaped(row.timestampText),
                             htmlEscaped(row.articleSn),
                             htmlEscaped(row.fetchedAt.isValid() ? row.fetchedAt.toString(Qt::ISODate) : QStringLiteral("-")),
                             QString::number(row.currentRevisionNo),
                             QString::number(row.latestRevisionNo),
                             statusBadgeHtml(BackupStateResolver::effectiveBackupStatus(row)),
                             statusBadgeHtml(BackupStateResolver::effectiveJobStatus(row)),
                             QString::number(row.imageCount),
                             QString::number(row.mediaCount),
                             urlLinkHtml(row.sourceUrl),
                             urlLinkHtml(row.canonicalUrl),
                             fileLinkHtml(row.localJsonPath),
                             fileLinkHtml(row.localHtmlPath),
                             previewHtml);
    return document;
}
}

BackupBrowseWidget::BackupBrowseWidget(StorageManager *storageManager, QWidget *parent)
    : QWidget(parent)
    , m_storageManager(storageManager)
{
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
    m_searchEdit->setPlaceholderText(QStringLiteral("제목 / articleSn 검색"));
    m_resultSummaryLabel = new QLabel(QStringLiteral("총 0건"));
    m_openJsonButton = new QPushButton(QStringLiteral("글 JSON"));
    m_openHtmlButton = new QPushButton(QStringLiteral("글 HTML"));
    m_openFolderButton = new QPushButton(QStringLiteral("글 폴더"));
    m_openSourceButton = new QPushButton(QStringLiteral("글 원본"));
    m_openCommentJsonButton = new QPushButton(QStringLiteral("댓글 JSON"));
    m_openCommentHtmlButton = new QPushButton(QStringLiteral("댓글 HTML"));
    m_openCommentFolderButton = new QPushButton(QStringLiteral("댓글 폴더"));
    m_openCommentSourceButton = new QPushButton(QStringLiteral("댓글 원본"));
    m_reloadTimer = new QTimer(this);
    m_reloadTimer->setSingleShot(true);
    m_reloadTimer->setInterval(200);

    auto *toolbarRow1 = new QHBoxLayout;
    toolbarRow1->addWidget(new QLabel(QStringLiteral("작업상태")));
    toolbarRow1->addWidget(m_statusFilter);
    toolbarRow1->addWidget(new QLabel(QStringLiteral("정렬")));
    toolbarRow1->addWidget(m_sortFilter);
    toolbarRow1->addWidget(new QLabel(QStringLiteral("Article Revision")));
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

    m_table = new QTableWidget(0, 8);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("board"),
        QStringLiteral("제목"),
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
    m_table->horizontalHeader()->resizeSection(1, 380);
    m_table->horizontalHeader()->resizeSection(2, 120);
    m_table->horizontalHeader()->resizeSection(3, 150);
    m_table->horizontalHeader()->resizeSection(4, 150);
    m_table->horizontalHeader()->resizeSection(5, 180);
    m_table->horizontalHeader()->resizeSection(6, 180);
    m_table->horizontalHeader()->resizeSection(7, 90);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setAlternatingRowColors(true);
    m_table->horizontalHeader()->setSortIndicatorShown(true);
    m_table->horizontalHeader()->setSectionsClickable(true);
    m_table->setSortingEnabled(false);

    m_detailView = new QTextBrowser;
    m_detailView->setOpenExternalLinks(true);
    m_detailView->setPlainText(QStringLiteral("게시글이 없습니다."));

    m_previewView = new QTextBrowser;
    m_previewView->setOpenExternalLinks(true);
    m_previewView->setHtml(QStringLiteral("<p>게시글 preview unavailable.</p>"));

    auto *commentHeaderRow = new QHBoxLayout;
    commentHeaderRow->addWidget(new QLabel(QStringLiteral("선택 글의 댓글")));
    m_commentSummaryLabel = new QLabel(QStringLiteral("선택 글의 댓글이 없습니다."));
    commentHeaderRow->addWidget(m_commentSummaryLabel, 1);
    commentHeaderRow->addWidget(m_openCommentJsonButton);
    commentHeaderRow->addWidget(m_openCommentHtmlButton);
    commentHeaderRow->addWidget(m_openCommentFolderButton);
    commentHeaderRow->addWidget(m_openCommentSourceButton);

    m_commentTable = new QTableWidget(0, 3);
    m_commentTable->setHorizontalHeaderLabels({
        QStringLiteral("작성자"),
        QStringLiteral("revision"),
        QStringLiteral("내용")
    });
    m_commentTable->horizontalHeader()->setStretchLastSection(false);
    m_commentTable->horizontalHeader()->setMinimumSectionSize(60);
    m_commentTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_commentTable->horizontalHeader()->resizeSection(0, 140);
    m_commentTable->horizontalHeader()->resizeSection(1, 90);
    m_commentTable->horizontalHeader()->resizeSection(2, 420);
    m_commentTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_commentTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_commentTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_commentTable->setAlternatingRowColors(true);
    m_commentTable->setSortingEnabled(false);

    auto *commentPane = new QWidget;
    auto *commentLayout = new QVBoxLayout(commentPane);
    commentLayout->setContentsMargins(0, 0, 0, 0);
    commentLayout->addLayout(commentHeaderRow);
    commentLayout->addWidget(m_commentTable, 1);

    m_detailView->setMinimumHeight(180);
    m_previewView->setMinimumHeight(320);
    commentPane->setMinimumHeight(180);

    auto *rightSplitter = new QSplitter(Qt::Vertical);
    rightSplitter->addWidget(m_detailView);
    rightSplitter->addWidget(m_previewView);
    rightSplitter->addWidget(commentPane);
    rightSplitter->setChildrenCollapsible(false);
    rightSplitter->setStretchFactor(0, 1);
    rightSplitter->setStretchFactor(1, 3);
    rightSplitter->setStretchFactor(2, 1);
    rightSplitter->setSizes({240, 620, 220});

    auto *splitter = new QSplitter;
    splitter->addWidget(m_table);
    splitter->addWidget(rightSplitter);
    splitter->setChildrenCollapsible(false);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 3);
    splitter->setSizes({420, 1040});

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(toolbarRow1);
    layout->addLayout(toolbarRow2);
    layout->addWidget(splitter, 1);

    connect(m_statusFilter, &QComboBox::currentTextChanged, this, &BackupBrowseWidget::reload);
    connect(m_sortFilter, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &BackupBrowseWidget::reload);
    connect(m_revisionFilter, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &BackupBrowseWidget::changeRevision);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &BackupBrowseWidget::reload);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &BackupBrowseWidget::showCurrentRecord);
    connect(m_table->horizontalHeader(), &QHeaderView::sectionClicked, this, &BackupBrowseWidget::handleHeaderSectionClicked);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int, int) {
        showCurrentRecord();
    });
    connect(m_commentTable, &QTableWidget::itemSelectionChanged, this, &BackupBrowseWidget::showCurrentComment);
    connect(m_commentTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        if (row >= 0) {
            m_commentTable->selectRow(row);
            showCurrentComment();
            openCurrentCommentDetailDialog();
        }
    });
    connect(m_openJsonButton, &QPushButton::clicked, this, &BackupBrowseWidget::openArticleLocalJson);
    connect(m_openHtmlButton, &QPushButton::clicked, this, &BackupBrowseWidget::openArticleLocalHtml);
    connect(m_openFolderButton, &QPushButton::clicked, this, &BackupBrowseWidget::openArticleContainingFolder);
    connect(m_openSourceButton, &QPushButton::clicked, this, &BackupBrowseWidget::openArticleSourceUrl);
    connect(m_openCommentJsonButton, &QPushButton::clicked, this, &BackupBrowseWidget::openCommentLocalJson);
    connect(m_openCommentHtmlButton, &QPushButton::clicked, this, &BackupBrowseWidget::openCommentLocalHtml);
    connect(m_openCommentFolderButton, &QPushButton::clicked, this, &BackupBrowseWidget::openCommentContainingFolder);
    connect(m_openCommentSourceButton, &QPushButton::clicked, this, &BackupBrowseWidget::openCommentSourceUrl);
    connect(m_reloadTimer, &QTimer::timeout, this, &BackupBrowseWidget::reload);
    connect(m_storageManager, &StorageManager::browseDataChanged, this, &BackupBrowseWidget::scheduleReload);

    clearArticleViews(QStringLiteral("게시글이 없습니다."));
    clearCommentViews(QStringLiteral("선택 글의 댓글이 없습니다."));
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
        if (section == 3 || section == 4 || section == 7) {
            m_headerSortOrder = Qt::DescendingOrder;
        } else {
            m_headerSortOrder = Qt::AscendingOrder;
        }
    }

    const QString previousRecordKey = m_currentArticleRecordKey;
    const int previousRevisionNo = m_currentArticleRevisionNo;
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
            m_currentArticleRevisionNo = previousRevisionNo;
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

void BackupBrowseWidget::showCurrentComment()
{
    const QList<QTableWidgetItem *> selected = m_commentTable->selectedItems();
    if (selected.isEmpty()) {
        m_currentCommentRecordKey.clear();
        m_currentCommentRevisionNo = 0;
        applyCommentActionState({});
        return;
    }

    const int row = selected.first()->row();
    QTableWidgetItem *keyItem = m_commentTable->item(row, 0);
    if (keyItem == nullptr) {
        m_currentCommentRecordKey.clear();
        m_currentCommentRevisionNo = 0;
        applyCommentActionState({});
        return;
    }

    m_currentCommentRecordKey = keyItem->data(Qt::UserRole).toString();
    if (!m_currentArticleSn.isEmpty()) {
        m_lastSelectedCommentByArticleSn.insert(m_currentArticleSn, m_currentCommentRecordKey);
    }

    const BrowseRecord detail = currentCommentDetail();
    if (detail.recordKey.isEmpty()) {
        m_currentCommentRevisionNo = 0;
        applyCommentActionState({});
        return;
    }

    m_currentCommentRevisionNo = detail.currentRevisionNo;
    applyCommentActionState(detail);
}

void BackupBrowseWidget::openCurrentCommentDetailDialog()
{
    const BrowseRecord detail = currentCommentDetail();
    if (detail.recordKey.isEmpty()) {
        return;
    }

    const CommentDetailDocument document = buildCommentDetailDocument(detail);

    QDialog dialog(this);
    dialog.setModal(true);
    dialog.setWindowTitle(QStringLiteral("댓글 상세 - comment %1").arg(safeText(detail.commentSn)));
    dialog.resize(980, 760);

    auto *layout = new QVBoxLayout(&dialog);

    auto *actionRow = new QHBoxLayout;
    auto *openJsonButton = new QPushButton(QStringLiteral("댓글 JSON"), &dialog);
    auto *openHtmlButton = new QPushButton(QStringLiteral("댓글 HTML"), &dialog);
    auto *openFolderButton = new QPushButton(QStringLiteral("댓글 폴더"), &dialog);
    auto *openSourceButton = new QPushButton(QStringLiteral("댓글 원본"), &dialog);
    openJsonButton->setEnabled(!detail.localJsonPath.isEmpty());
    openHtmlButton->setEnabled(!detail.localHtmlPath.isEmpty());
    openFolderButton->setEnabled(!detail.localJsonPath.isEmpty() || !detail.localHtmlPath.isEmpty());
    openSourceButton->setEnabled(!detail.sourceUrl.isEmpty() || !detail.canonicalUrl.isEmpty());
    actionRow->addWidget(openJsonButton);
    actionRow->addWidget(openHtmlButton);
    actionRow->addWidget(openFolderButton);
    actionRow->addWidget(openSourceButton);
    actionRow->addStretch(1);
    layout->addLayout(actionRow);

    auto *detailView = new QTextBrowser(&dialog);
    detailView->setOpenExternalLinks(true);
    detailView->document()->setBaseUrl(document.baseUrl);
    detailView->setHtml(document.html);
    layout->addWidget(detailView, 1);

    auto *buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttonBox);

    connect(openJsonButton, &QPushButton::clicked, &dialog, [detail]() {
        if (!detail.localJsonPath.isEmpty()) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(detail.localJsonPath));
        }
    });
    connect(openHtmlButton, &QPushButton::clicked, &dialog, [detail]() {
        if (!detail.localHtmlPath.isEmpty()) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(detail.localHtmlPath));
        }
    });
    connect(openFolderButton, &QPushButton::clicked, &dialog, [detail]() {
        const QString path = !detail.localHtmlPath.isEmpty() ? detail.localHtmlPath : detail.localJsonPath;
        if (!path.isEmpty()) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
        }
    });
    connect(openSourceButton, &QPushButton::clicked, &dialog, [detail]() {
        const QString url = !detail.sourceUrl.isEmpty() ? detail.sourceUrl : detail.canonicalUrl;
        if (!url.isEmpty()) {
            QDesktopServices::openUrl(QUrl(url));
        }
    });

    dialog.exec();
}

void BackupBrowseWidget::populateTable()
{
    const QString previousRecordKey = m_currentArticleRecordKey;
    const int previousRevisionNo = m_currentArticleRevisionNo;
    const int previousScrollValue = m_table->verticalScrollBar() != nullptr
        ? m_table->verticalScrollBar()->value()
        : 0;

    const QList<BrowseRecord> rows = m_storageManager->browseRecords(QStringLiteral("article"),
                                                                     m_searchEdit->text(),
                                                                     m_statusFilter->currentText(),
                                                                     m_sortFilter->currentData().toString());
    m_resultSummaryLabel->setText(QStringLiteral("총 %1건").arg(rows.size()));

    m_table->setSortingEnabled(false);
    m_table->setRowCount(0);
    int selectedRow = -1;
    {
        QSignalBlocker blocker(m_table);
        for (int i = 0; i < rows.size(); ++i) {
            const BrowseRecord &row = rows.at(i);
            m_table->insertRow(i);

            auto *boardItem = new QTableWidgetItem(safeText(row.boardCd));
            boardItem->setData(Qt::UserRole, row.recordKey);
            m_table->setItem(i, 0, boardItem);
            m_table->setItem(i, 1, new QTableWidgetItem(safeText(row.title)));
            m_table->setItem(i, 2, new QTableWidgetItem(safeText(row.authorDisplay)));
            m_table->setItem(i, 3, new QTableWidgetItem(safeText(row.timestampText)));
            m_table->setItem(i, 4, new QTableWidgetItem(row.fetchedAt.isValid() ? row.fetchedAt.toString(Qt::ISODate) : QStringLiteral("-")));
            auto *backupStatusItem = new QTableWidgetItem(BackupStateResolver::expandedBackupStatusText(row));
            applyStatusStyle(backupStatusItem, BackupStateResolver::effectiveBackupStatus(row));
            m_table->setItem(i, 5, backupStatusItem);
            auto *jobStatusItem = new QTableWidgetItem(BackupStateResolver::expandedJobStatusText(row));
            applyStatusStyle(jobStatusItem, BackupStateResolver::effectiveJobStatus(row));
            m_table->setItem(i, 6, jobStatusItem);
            m_table->setItem(i, 7, new QTableWidgetItem(row.currentRevisionNo > 0
                                                            ? QStringLiteral("rev_%1").arg(row.currentRevisionNo, 4, 10, QChar('0'))
                                                            : QStringLiteral("-")));

            if (!previousRecordKey.isEmpty() && row.recordKey == previousRecordKey) {
                selectedRow = i;
            }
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

        if (selectedRow < 0 && !rows.isEmpty()) {
            selectedRow = 0;
        }
        if (selectedRow >= 0) {
            m_table->selectRow(selectedRow);
        }
    }

    if (rows.isEmpty()) {
        m_revisionFilter->clear();
        m_currentArticleRecordKey.clear();
        m_currentArticleSn.clear();
        m_currentArticleRevisionNo = 0;
        m_currentCommentRecordKey.clear();
        m_currentCommentRevisionNo = 0;
        clearArticleViews(QStringLiteral("게시글이 없습니다."));
        clearCommentViews(QStringLiteral("선택 글의 댓글이 없습니다."));
        return;
    }

    if (m_table->verticalScrollBar() != nullptr) {
        m_table->verticalScrollBar()->setValue(previousScrollValue);
    }

    QTableWidgetItem *selectedKeyItem = m_table->item(selectedRow, 0);
    const QString selectedRecordKey = selectedKeyItem != nullptr
        ? selectedKeyItem->data(Qt::UserRole).toString()
        : QString();
    if (!previousRecordKey.isEmpty() && selectedRecordKey == previousRecordKey) {
        m_currentArticleRevisionNo = previousRevisionNo;
    }
    showRecordDetail(selectedRecordKey);
}

void BackupBrowseWidget::showRecordDetail(const QString &recordKey)
{
    if (recordKey.isEmpty()) {
        clearArticleViews(QStringLiteral("게시글이 없습니다."));
        clearCommentViews(QStringLiteral("선택 글의 댓글이 없습니다."));
        return;
    }

    const QList<int> revisions = m_storageManager->revisionNumbers(recordKey);
    const bool sameRecord = (m_currentArticleRecordKey == recordKey);
    m_currentArticleRecordKey = recordKey;

    m_revisionFilter->blockSignals(true);
    m_revisionFilter->clear();
    m_revisionFilter->addItem(QStringLiteral("latest"), 0);
    for (const int revision : revisions) {
        m_revisionFilter->addItem(QStringLiteral("rev_%1").arg(revision, 4, 10, QChar('0')), revision);
    }

    int selectedIndex = 0;
    if (sameRecord && m_currentArticleRevisionNo > 0) {
        selectedIndex = m_revisionFilter->findData(m_currentArticleRevisionNo);
        if (selectedIndex < 0) {
            selectedIndex = 0;
        }
    }
    m_revisionFilter->setCurrentIndex(selectedIndex);
    m_revisionFilter->blockSignals(false);
    m_currentArticleRevisionNo = m_revisionFilter->currentData().toInt();

    const BrowseRecord row = m_storageManager->browseRecord(recordKey, m_currentArticleRevisionNo);
    if (row.recordKey.isEmpty()) {
        m_currentArticleRevisionNo = 0;
        m_currentArticleSn.clear();
        clearArticleViews(QStringLiteral("선택 게시글을 불러오지 못했습니다."));
        clearCommentViews(QStringLiteral("선택 글의 댓글을 불러오지 못했습니다."));
        return;
    }

    m_currentArticleRevisionNo = row.currentRevisionNo;
    m_currentArticleSn = row.articleSn;
    updateArticleDetailViews(row);
    loadThreadComments(row.articleSn);
}

void BackupBrowseWidget::changeRevision()
{
    if (m_currentArticleRecordKey.isEmpty()) {
        return;
    }

    m_currentArticleRevisionNo = m_revisionFilter->currentData().toInt();
    const BrowseRecord row = m_storageManager->browseRecord(m_currentArticleRecordKey, m_currentArticleRevisionNo);
    if (row.recordKey.isEmpty()) {
        return;
    }
    m_currentArticleRevisionNo = row.currentRevisionNo;
    m_currentArticleSn = row.articleSn;
    updateArticleDetailViews(row);
    loadThreadComments(row.articleSn);
}

void BackupBrowseWidget::loadThreadComments(const QString &articleSn)
{
    m_commentTable->setRowCount(0);
    m_currentCommentRecordKey.clear();
    m_currentCommentRevisionNo = 0;

    if (articleSn.isEmpty()) {
        clearCommentViews(QStringLiteral("선택 글의 댓글이 없습니다."));
        return;
    }

    const QList<BrowseRecord> rows = m_storageManager->browseThreadCommentsByArticle(articleSn, QStringLiteral("created_asc"));
    m_commentSummaryLabel->setText(commentSummaryText(rows));

    int selectedRow = -1;
    const QString preferredCommentKey = m_lastSelectedCommentByArticleSn.value(articleSn);
    {
        QSignalBlocker blocker(m_commentTable);
        for (int i = 0; i < rows.size(); ++i) {
            const BrowseRecord &row = rows.at(i);
            m_commentTable->insertRow(i);

            auto *authorItem = new QTableWidgetItem(safeText(row.authorDisplay));
            authorItem->setData(Qt::UserRole, row.recordKey);
            m_commentTable->setItem(i, 0, authorItem);
            m_commentTable->setItem(i, 1, new QTableWidgetItem(row.currentRevisionNo > 0
                                                                    ? QStringLiteral("rev_%1").arg(row.currentRevisionNo, 4, 10, QChar('0'))
                                                                    : QStringLiteral("-")));
            m_commentTable->setItem(i, 2, new QTableWidgetItem(previewText(row)));

            if (!preferredCommentKey.isEmpty() && row.recordKey == preferredCommentKey) {
                selectedRow = i;
            }
        }
        if (selectedRow < 0 && !rows.isEmpty()) {
            selectedRow = 0;
        }
        if (selectedRow >= 0) {
            m_commentTable->selectRow(selectedRow);
        }
    }

    if (rows.isEmpty()) {
        clearCommentViews(QStringLiteral("선택 글의 댓글이 없습니다."));
        return;
    }

    showCurrentComment();
}

void BackupBrowseWidget::openArticleLocalJson()
{
    if (m_currentArticleRecordKey.isEmpty()) {
        return;
    }

    const BrowseRecord row = m_storageManager->browseRecord(m_currentArticleRecordKey, m_currentArticleRevisionNo);
    if (row.localJsonPath.isEmpty()) {
        return;
    }

    QDesktopServices::openUrl(QUrl::fromLocalFile(row.localJsonPath));
}

void BackupBrowseWidget::openArticleLocalHtml()
{
    if (m_currentArticleRecordKey.isEmpty()) {
        return;
    }

    const BrowseRecord row = m_storageManager->browseRecord(m_currentArticleRecordKey, m_currentArticleRevisionNo);
    if (row.localHtmlPath.isEmpty()) {
        return;
    }

    QDesktopServices::openUrl(QUrl::fromLocalFile(row.localHtmlPath));
}

void BackupBrowseWidget::openArticleContainingFolder()
{
    if (m_currentArticleRecordKey.isEmpty()) {
        return;
    }

    const BrowseRecord row = m_storageManager->browseRecord(m_currentArticleRecordKey, m_currentArticleRevisionNo);
    const QString path = !row.localHtmlPath.isEmpty() ? row.localHtmlPath : row.localJsonPath;
    if (path.isEmpty()) {
        return;
    }

    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
}

void BackupBrowseWidget::openArticleSourceUrl()
{
    if (m_currentArticleRecordKey.isEmpty()) {
        return;
    }

    const BrowseRecord row = m_storageManager->browseRecord(m_currentArticleRecordKey, m_currentArticleRevisionNo);
    const QString url = !row.sourceUrl.isEmpty() ? row.sourceUrl : row.canonicalUrl;
    if (url.isEmpty()) {
        return;
    }

    QDesktopServices::openUrl(QUrl(url));
}

void BackupBrowseWidget::openCommentLocalJson()
{
    const BrowseRecord row = currentCommentDetail();
    if (row.localJsonPath.isEmpty()) {
        return;
    }

    QDesktopServices::openUrl(QUrl::fromLocalFile(row.localJsonPath));
}

void BackupBrowseWidget::openCommentLocalHtml()
{
    const BrowseRecord row = currentCommentDetail();
    if (row.localHtmlPath.isEmpty()) {
        return;
    }

    QDesktopServices::openUrl(QUrl::fromLocalFile(row.localHtmlPath));
}

void BackupBrowseWidget::openCommentContainingFolder()
{
    const BrowseRecord row = currentCommentDetail();
    const QString path = !row.localHtmlPath.isEmpty() ? row.localHtmlPath : row.localJsonPath;
    if (path.isEmpty()) {
        return;
    }

    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
}

void BackupBrowseWidget::openCommentSourceUrl()
{
    const BrowseRecord row = currentCommentDetail();
    const QString url = !row.sourceUrl.isEmpty() ? row.sourceUrl : row.canonicalUrl;
    if (url.isEmpty()) {
        return;
    }

    QDesktopServices::openUrl(QUrl(url));
}

void BackupBrowseWidget::updateArticleDetailViews(const BrowseRecord &row)
{
    applyArticleActionState(row);

    const QString detailHtml = QStringLiteral(
        "<html><body style=\"font-family:'Noto Sans CJK KR','Malgun Gothic',sans-serif; font-size:13px;\">"
        "<h3 style=\"margin:0 0 8px 0; white-space:normal; overflow-wrap:anywhere; word-break:break-word;\">%1</h3>"
        "<p style=\"margin:0 0 10px 0; color:#555;\">게시글 백업 항목</p>"
        "<p style=\"margin:0 0 12px 0;\">%2&nbsp;%3&nbsp;%4&nbsp;%5</p>"
        "<table cellspacing=\"0\" cellpadding=\"4\" style=\"width:100%%; border-collapse:collapse;\">"
        "<tr><td><b>board</b></td><td>%6</td><td><b>작성자</b></td><td>%7</td></tr>"
        "<tr><td><b>article_sn</b></td><td>%8</td><td><b>작성일시</b></td><td>%9</td></tr>"
        "<tr><td><b>수집시각</b></td><td>%10</td><td><b>작업갱신시각</b></td><td>%11</td></tr>"
        "<tr><td><b>parser</b></td><td>%12</td><td><b>revision</b></td><td>%13 / latest %14</td></tr>"
        "<tr><td><b>image_count</b></td><td>%15</td><td><b>page_type</b></td><td>%16</td></tr>"
        "<tr><td><b>article 단계</b></td><td>%17</td><td><b>comment thread 단계</b></td><td>%18</td></tr>"
        "<tr><td><b>record_key</b></td><td colspan=\"3\">%19</td></tr>"
        "<tr><td><b>원본 URL</b></td><td colspan=\"3\">%20</td></tr>"
        "<tr><td><b>canonical URL</b></td><td colspan=\"3\">%21</td></tr>"
        "<tr><td><b>local_json</b></td><td colspan=\"3\">%22</td></tr>"
        "<tr><td><b>local_html</b></td><td colspan=\"3\">%23</td></tr>"
        "</table>"
        "<div style=\"margin-top:12px; padding:10px; background:#f7f7f7; border:1px solid #e5e5e5; border-radius:8px;\">"
        "<b>텍스트 미리보기</b><br><span style=\"white-space:pre-wrap;\">%24</span>"
        "</div>"
        "</body></html>")
                                   .arg(htmlEscaped(row.title),
                                        statusBadgeHtml(BackupStateResolver::effectiveBackupStatus(row)),
                                        statusBadgeHtml(BackupStateResolver::effectiveJobStatus(row)),
                                        boolBadgeHtml(row.tombstone, QStringLiteral("tombstone"), QStringLiteral("normal")),
                                        boolBadgeHtml(row.missingHref, QStringLiteral("missing_href"), QStringLiteral("href_ok")),
                                        htmlEscaped(row.boardCd),
                                        htmlEscaped(row.authorDisplay),
                                        htmlEscaped(row.articleSn),
                                        htmlEscaped(row.timestampText),
                                        htmlEscaped(row.fetchedAt.isValid() ? row.fetchedAt.toString(Qt::ISODate) : QStringLiteral("-")),
                                        htmlEscaped(row.jobUpdatedAt.isValid() ? row.jobUpdatedAt.toString(Qt::ISODate) : QStringLiteral("-")),
                                        htmlEscaped(row.parserVersion),
                                        QString::number(row.currentRevisionNo),
                                        QString::number(row.latestRevisionNo),
                                        QString::number(row.imageCount),
                                        htmlEscaped(row.pageType),
                                        statusBadgeHtml(row.articleJobStatus),
                                        statusBadgeHtml(row.commentThreadJobStatus),
                                        htmlEscaped(row.recordKey),
                                        urlLinkHtml(row.sourceUrl),
                                        urlLinkHtml(row.canonicalUrl),
                                        fileLinkHtml(row.localJsonPath),
                                        fileLinkHtml(row.localHtmlPath),
                                        htmlEscaped(row.bodyText));
    m_detailView->setHtml(detailHtml);

    QFile htmlFile(row.localHtmlPath);
    if (!row.localHtmlPath.isEmpty() && htmlFile.open(QIODevice::ReadOnly)) {
        const QString html = QString::fromUtf8(htmlFile.readAll());
        const QUrl baseUrl = QUrl::fromLocalFile(QFileInfo(row.localHtmlPath).absolutePath() + QStringLiteral("/"));
        m_previewView->document()->setBaseUrl(baseUrl);
        m_previewView->setHtml(html);
        return;
    }

    m_previewView->document()->setBaseUrl(QUrl());
    const QString fallbackHtml = QStringLiteral(
        "<html><body><h3 style=\"white-space:normal; overflow-wrap:anywhere; word-break:break-word;\">%1</h3><pre style=\"white-space: pre-wrap; font-family: monospace;\">%2</pre></body></html>")
                                     .arg(safeText(row.title).toHtmlEscaped(),
                                          safeText(row.bodyText).toHtmlEscaped());
    m_previewView->setHtml(fallbackHtml);
}

void BackupBrowseWidget::clearArticleViews(const QString &message)
{
    m_detailView->setPlainText(message);
    m_previewView->document()->setBaseUrl(QUrl());
    m_previewView->setHtml(QStringLiteral("<p>%1</p>").arg(message.toHtmlEscaped()));
    applyArticleActionState({});
}

BrowseRecord BackupBrowseWidget::currentCommentDetail() const
{
    if (m_currentCommentRecordKey.isEmpty()) {
        return {};
    }
    return m_storageManager->browseRecord(m_currentCommentRecordKey, 0);
}

void BackupBrowseWidget::clearCommentViews(const QString &message)
{
    m_commentSummaryLabel->setText(message);
    m_commentTable->setRowCount(0);
    m_currentCommentRecordKey.clear();
    m_currentCommentRevisionNo = 0;
    applyCommentActionState({});
}

void BackupBrowseWidget::applyArticleActionState(const BrowseRecord &row)
{
    m_openJsonButton->setEnabled(!row.localJsonPath.isEmpty());
    m_openHtmlButton->setEnabled(!row.localHtmlPath.isEmpty());
    m_openFolderButton->setEnabled(!row.localJsonPath.isEmpty() || !row.localHtmlPath.isEmpty());
    m_openSourceButton->setEnabled(!row.sourceUrl.isEmpty() || !row.canonicalUrl.isEmpty());
}

void BackupBrowseWidget::applyCommentActionState(const BrowseRecord &row)
{
    m_openCommentJsonButton->setEnabled(!row.localJsonPath.isEmpty());
    m_openCommentHtmlButton->setEnabled(!row.localHtmlPath.isEmpty());
    m_openCommentFolderButton->setEnabled(!row.localJsonPath.isEmpty() || !row.localHtmlPath.isEmpty());
    m_openCommentSourceButton->setEnabled(!row.sourceUrl.isEmpty() || !row.canonicalUrl.isEmpty());
}
