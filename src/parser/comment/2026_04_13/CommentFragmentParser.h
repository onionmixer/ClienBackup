#pragma once

#include "core/BackupTypes.h"

#include <QList>
#include <QString>

class CommentFragmentParser
{
public:
    static QString version();
    static QList<CommentDetailRecord> parse(const QString &boardCd,
                                            const QString &articleSn,
                                            const QString &canonicalUrl,
                                            const QString &html);

private:
    static QList<QString> splitRows(const QString &html);
    static CommentDetailRecord parseRow(const QString &boardCd,
                                        const QString &articleSn,
                                        const QString &canonicalUrl,
                                        const QString &rowHtml);
    static QString extractFirst(const QString &html, const QRegularExpression &rx);
    static QString extractDivBlock(const QString &html, const QString &classNeedle);
    static QString stripHtml(const QString &html);
    static QString canonicalizeUrl(const QString &urlString);
    static QList<ArticleImageRecord> extractImages(const QString &bodyHtml);
    static QList<CommentMediaRecord> extractMedia(const QString &rowHtml, const QString &bodyHtml);
};
