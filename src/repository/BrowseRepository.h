#pragma once

#include "core/BackupTypes.h"

#include <QString>

class BrowseRepository
{
public:
    BrowseRepository(const QString &connectionName, const QString &boardCd);

    QList<BrowseRecord> browseRecords(const QString &typeFilter,
                                      const QString &searchText,
                                      const QString &jobStatusFilter,
                                      const QString &sortOrder) const;
    BrowseRecord browseRecord(const QString &recordKey, int revisionNo) const;
    QList<int> revisionNumbers(const QString &recordKey) const;
    QList<BrowseRecord> browseThreadCommentsByArticle(const QString &articleSn,
                                                      const QString &sortOrder = QStringLiteral("created_asc")) const;

private:
    QString m_connectionName;
    QString m_boardCd;
};
