#pragma once

#include "core/BackupTypes.h"

#include <QString>

class SeedRepository
{
public:
    SeedRepository(const QString &connectionName, const QString &boardCd);

    bool setSeedStatus(const QString &recordKey, const QString &statusText) const;
    bool upsertSeedPage(const SeedPageSnapshot &snapshot) const;
    QList<BrowseRecord> articleSeedRecords(bool onlyPending) const;
    QList<BrowseRecord> commentSourceArticleRecords(bool onlyPending) const;

private:
    QString m_connectionName;
    QString m_boardCd;
};
