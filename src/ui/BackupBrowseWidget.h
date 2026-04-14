#pragma once

#include "core/BackupTypes.h"

#include <QHash>
#include <QWidget>

class StorageManager;
class QLineEdit;
class QTableWidget;
class QTextBrowser;
class QComboBox;
class QPushButton;
class QLabel;
class QTimer;

class BackupBrowseWidget : public QWidget
{
    Q_OBJECT

public:
    explicit BackupBrowseWidget(StorageManager *storageManager, QWidget *parent = nullptr);

public slots:
    void reload();

private slots:
    void scheduleReload();
    void handleHeaderSectionClicked(int section);
    void showCurrentRecord();
    void showCurrentComment();
    void openCurrentCommentDetailDialog();
    void changeRevision();
    void openArticleLocalJson();
    void openArticleLocalHtml();
    void openArticleContainingFolder();
    void openArticleSourceUrl();
    void openCommentLocalJson();
    void openCommentLocalHtml();
    void openCommentContainingFolder();
    void openCommentSourceUrl();

private:
    void populateTable();
    void showRecordDetail(const QString &recordKey);
    void loadThreadComments(const QString &articleSn);
    void updateArticleDetailViews(const BrowseRecord &row);
    BrowseRecord currentCommentDetail() const;
    void clearArticleViews(const QString &message);
    void clearCommentViews(const QString &message);
    void applyArticleActionState(const BrowseRecord &row);
    void applyCommentActionState(const BrowseRecord &row);

    StorageManager *m_storageManager;
    QComboBox *m_statusFilter;
    QComboBox *m_sortFilter;
    QComboBox *m_revisionFilter;
    QLineEdit *m_searchEdit;
    QLabel *m_resultSummaryLabel;
    QTableWidget *m_table;
    QTextBrowser *m_detailView;
    QTextBrowser *m_previewView;
    QLabel *m_commentSummaryLabel;
    QTableWidget *m_commentTable;
    QPushButton *m_openJsonButton;
    QPushButton *m_openHtmlButton;
    QPushButton *m_openFolderButton;
    QPushButton *m_openSourceButton;
    QPushButton *m_openCommentJsonButton;
    QPushButton *m_openCommentHtmlButton;
    QPushButton *m_openCommentFolderButton;
    QPushButton *m_openCommentSourceButton;
    QTimer *m_reloadTimer;
    QString m_currentArticleRecordKey;
    QString m_currentArticleSn;
    int m_currentArticleRevisionNo = 0;
    QString m_currentCommentRecordKey;
    int m_currentCommentRevisionNo = 0;
    QHash<QString, QString> m_lastSelectedCommentByArticleSn;
    int m_headerSortColumn = -1;
    Qt::SortOrder m_headerSortOrder = Qt::AscendingOrder;
};
