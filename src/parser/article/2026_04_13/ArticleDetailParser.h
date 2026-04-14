#pragma once

#include "core/BackupTypes.h"

#include <QString>

class ArticleDetailParser
{
public:
    static QString version();
    static ArticleDetailRecord parse(const QString &sourceUrl, const QString &html);

private:
    static QString extractInputValue(const QString &html, const QString &inputId);
    static QString extractDivBlock(const QString &html, const QString &classNeedle);
    static QString extractFirst(const QString &html, const QRegularExpression &rx);
    static QString stripHtml(const QString &html);
    static QString canonicalizeUrl(const QString &urlString);
    static QList<ArticleImageRecord> extractImages(const QString &bodyHtml);
    static int parseCountText(const QString &text);
    static int extractCommentCountExpected(const QString &html);
    static int extractCommentRowCountObserved(const QString &html);
};
