#pragma once

#include "core/BackupTypes.h"

#include <QString>

class BackupStateResolver
{
public:
    static QString effectiveBackupStatusExpr(const QString &seedAlias = QStringLiteral("s"),
                                             const QString &queueAlias = QStringLiteral("qj"),
                                             const QString &articleJobAlias = QStringLiteral("aj"),
                                             const QString &commentJobAlias = QStringLiteral("cj"));
    static QString effectiveJobStatusExpr(const QString &seedAlias = QStringLiteral("s"),
                                          const QString &queueAlias = QStringLiteral("qj"),
                                          const QString &articleJobAlias = QStringLiteral("aj"),
                                          const QString &commentJobAlias = QStringLiteral("cj"));

    static QString effectiveBackupStatus(const BrowseRecord &row);
    static QString effectiveJobStatus(const BrowseRecord &row);
    static QString expandedBackupStatusText(const BrowseRecord &row);
    static QString expandedJobStatusText(const BrowseRecord &row);
};
