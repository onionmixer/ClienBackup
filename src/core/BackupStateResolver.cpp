#include "core/BackupStateResolver.h"

namespace {
QString fallbackStatus(const QString &value, const QString &fallback = QStringLiteral("queued"))
{
    return value.isEmpty() ? fallback : value;
}

bool isDoneLike(const QString &value)
{
    return value == QStringLiteral("done") || value == QStringLiteral("tombstone");
}

QString safeText(const QString &value)
{
    return value.isEmpty() ? QStringLiteral("-") : value;
}
}

QString BackupStateResolver::effectiveBackupStatusExpr(const QString &seedAlias,
                                                       const QString &queueAlias,
                                                       const QString &articleJobAlias,
                                                       const QString &commentJobAlias)
{
    Q_UNUSED(queueAlias);
    return QStringLiteral(
        "CASE "
        "WHEN %1.entity_type='article' THEN "
        "  CASE "
        "    WHEN %1.tombstone=1 OR %1.status_text='tombstone' OR COALESCE(%2.status, '')='tombstone' THEN 'tombstone' "
        "    WHEN COALESCE(%2.status, 'queued') NOT IN ('done','tombstone') THEN 'partial' "
        "    WHEN COALESCE(%3.status, 'queued') NOT IN ('done','tombstone') THEN 'partial' "
        "    ELSE 'backed_up' "
        "  END "
        "ELSE %1.status_text "
        "END")
        .arg(seedAlias, articleJobAlias, commentJobAlias);
}

QString BackupStateResolver::effectiveJobStatusExpr(const QString &seedAlias,
                                                    const QString &queueAlias,
                                                    const QString &articleJobAlias,
                                                    const QString &commentJobAlias)
{
    return QStringLiteral(
        "CASE "
        "WHEN %1.entity_type='article' THEN "
        "  CASE "
        "    WHEN COALESCE(%2.status, '')='tombstone' OR %1.tombstone=1 OR %1.status_text='tombstone' THEN 'tombstone' "
        "    WHEN COALESCE(%2.status, 'queued') NOT IN ('done','tombstone') THEN COALESCE(%2.status, 'queued') "
        "    WHEN COALESCE(%3.status, 'queued') NOT IN ('done','tombstone') THEN COALESCE(%3.status, 'queued') "
        "    WHEN COALESCE(%3.status, '')='tombstone' THEN 'tombstone' "
        "    ELSE COALESCE(%3.status, %2.status, '') "
        "  END "
        "ELSE COALESCE(%4.status, '') "
        "END")
        .arg(seedAlias, articleJobAlias, commentJobAlias, queueAlias);
}

QString BackupStateResolver::effectiveBackupStatus(const BrowseRecord &row)
{
    if (row.entityType != QStringLiteral("article")) {
        return row.statusText;
    }
    if (row.tombstone || row.statusText == QStringLiteral("tombstone") || row.articleJobStatus == QStringLiteral("tombstone")) {
        return QStringLiteral("tombstone");
    }
    if (!isDoneLike(fallbackStatus(row.articleJobStatus))) {
        return QStringLiteral("partial");
    }
    if (!isDoneLike(fallbackStatus(row.commentThreadJobStatus))) {
        return QStringLiteral("partial");
    }
    return QStringLiteral("backed_up");
}

QString BackupStateResolver::effectiveJobStatus(const BrowseRecord &row)
{
    if (row.entityType != QStringLiteral("article")) {
        return row.jobStatus;
    }
    const QString articleStatus = fallbackStatus(row.articleJobStatus);
    const QString commentStatus = fallbackStatus(row.commentThreadJobStatus);
    if (row.tombstone || row.statusText == QStringLiteral("tombstone") || row.articleJobStatus == QStringLiteral("tombstone")) {
        return QStringLiteral("tombstone");
    }
    if (!isDoneLike(articleStatus)) {
        return articleStatus;
    }
    if (!isDoneLike(commentStatus)) {
        return commentStatus;
    }
    if (row.commentThreadJobStatus == QStringLiteral("tombstone")) {
        return QStringLiteral("tombstone");
    }
    return row.commentThreadJobStatus.isEmpty() ? row.articleJobStatus : row.commentThreadJobStatus;
}

QString BackupStateResolver::expandedBackupStatusText(const BrowseRecord &row)
{
    if (row.entityType != QStringLiteral("article")) {
        return row.statusText.isEmpty() ? QStringLiteral("-") : row.statusText;
    }
    if (effectiveBackupStatus(row) == QStringLiteral("tombstone")) {
        return QStringLiteral("tombstone");
    }

    const QString articleState = safeText(row.articleJobStatus);
    const QString commentState = safeText(row.commentThreadJobStatus);
    if (isDoneLike(row.articleJobStatus) && isDoneLike(row.commentThreadJobStatus)) {
        return QStringLiteral("article/backed_up + comment/backed_up");
    }
    if (isDoneLike(row.articleJobStatus)) {
        return QStringLiteral("article/backed_up + comment/%1").arg(commentState);
    }
    return QStringLiteral("article/%1 + comment/%2").arg(articleState, commentState);
}

QString BackupStateResolver::expandedJobStatusText(const BrowseRecord &row)
{
    if (row.entityType != QStringLiteral("article")) {
        return row.jobStatus.isEmpty() ? QStringLiteral("-") : row.jobStatus;
    }
    return QStringLiteral("article:%1 / comment:%2")
        .arg(safeText(row.articleJobStatus), safeText(row.commentThreadJobStatus));
}
