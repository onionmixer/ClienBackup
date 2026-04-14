#pragma once

#include "core/BackupTypes.h"

#include <QWidget>

class StorageManager;
class QLineEdit;
class QTableWidget;
class QTextBrowser;
class QComboBox;
class QTableWidgetItem;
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
    void changeRevision();
    void openLocalJson();
    void openLocalHtml();
    void openContainingFolder();
    void openSourceUrl();

private:
    void populateTable();
    void showRecordDetail(const QString &recordKey);
    void updateDetailViews(const BrowseRecord &row);

    StorageManager *m_storageManager;
    QComboBox *m_typeFilter;
    QComboBox *m_statusFilter;
    QComboBox *m_sortFilter;
    QComboBox *m_revisionFilter;
    QLineEdit *m_searchEdit;
    QLabel *m_resultSummaryLabel;
    QTableWidget *m_table;
    QTextBrowser *m_detailView;
    QTextBrowser *m_previewView;
    QPushButton *m_openJsonButton;
    QPushButton *m_openHtmlButton;
    QPushButton *m_openFolderButton;
    QPushButton *m_openSourceButton;
    QTimer *m_reloadTimer;
    QString m_currentRecordKey;
    int m_currentRevisionNo = 0;
    int m_headerSortColumn = -1;
    Qt::SortOrder m_headerSortOrder = Qt::AscendingOrder;
};
