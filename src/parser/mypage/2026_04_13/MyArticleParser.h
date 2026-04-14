#pragma once

#include "core/BackupTypes.h"

#include <QString>

class MyArticleParser
{
public:
    static QString version();
    static SeedPageSnapshot parsePage(SeedPageType type, int pageNo, const QString &html);

private:
    static QList<QString> splitRows(const QString &html);
    static SeedRowRecord parseRow(SeedPageType type, const QString &rowHtml);
    static QString stripHtml(const QString &html);
    static QString canonicalizeUrl(const QString &urlString);
};
