#include "core/RecordKey.h"

#include <QRegularExpression>

namespace {
QString normalizeRevisionSuffix(int revisionNo)
{
    return QString::number(revisionNo).rightJustified(4, QChar('0'));
}
}

bool RecordKeyParts::isValid() const
{
    switch (kind) {
    case RecordKeyKind::Article:
        return !articleSn.isEmpty();
    case RecordKeyKind::Comment:
        return !articleSn.isEmpty() && !commentSn.isEmpty();
    case RecordKeyKind::Source:
        return !sourceUrl.isEmpty();
    case RecordKeyKind::Unknown:
        return false;
    }
    return false;
}

QString RecordKeyParts::baseKey() const
{
    switch (kind) {
    case RecordKeyKind::Article:
        return RecordKey::article(articleSn);
    case RecordKeyKind::Comment:
        return RecordKey::comment(articleSn, commentSn);
    case RecordKeyKind::Source:
        return RecordKey::source(sourceUrl);
    case RecordKeyKind::Unknown:
        return QString();
    }
    return QString();
}

QString RecordKey::article(const QString &articleSn)
{
    return QStringLiteral("article:%1").arg(articleSn);
}

QString RecordKey::comment(const QString &articleSn, const QString &commentSn)
{
    return QStringLiteral("comment:%1:%2").arg(articleSn, commentSn);
}

QString RecordKey::source(const QString &sourceUrl)
{
    return QStringLiteral("source:%1").arg(sourceUrl);
}

QString RecordKey::unknown(const QString &hint)
{
    return QStringLiteral("unknown:%1").arg(hint);
}

QString RecordKey::fromSeedRow(const SeedRowRecord &row)
{
    if (!row.commentSn.isEmpty()) {
        return comment(row.articleSn, row.commentSn);
    }
    if (!row.articleSn.isEmpty()) {
        return article(row.articleSn);
    }
    if (!row.sourceUrl.isEmpty()) {
        return source(row.sourceUrl);
    }
    return unknown(row.title);
}

QString RecordKey::withRevision(const QString &baseKey, int revisionNo)
{
    return QStringLiteral("%1#rev_%2").arg(baseKey, normalizeRevisionSuffix(revisionNo));
}

QString RecordKey::articleRevision(const QString &articleSn, int revisionNo)
{
    return withRevision(article(articleSn), revisionNo);
}

QString RecordKey::commentRevision(const QString &articleSn, const QString &commentSn, int revisionNo)
{
    return withRevision(comment(articleSn, commentSn), revisionNo);
}

RecordKeyParts RecordKey::parse(const QString &key)
{
    RecordKeyParts parts;
    static const QRegularExpression commentRx(QStringLiteral(R"(^comment:([^:#]+):([^#]+?)(?:#rev_(\d+))?$)"));
    static const QRegularExpression articleRx(QStringLiteral(R"(^article:([^#]+?)(?:#rev_(\d+))?$)"));
    static const QRegularExpression sourceRx(QStringLiteral(R"(^source:(.+)$)"));

    QRegularExpressionMatch match = commentRx.match(key);
    if (match.hasMatch()) {
        parts.kind = RecordKeyKind::Comment;
        parts.articleSn = match.captured(1);
        parts.commentSn = match.captured(2);
        if (!match.captured(3).isEmpty()) {
            parts.hasRevision = true;
            parts.revisionNo = match.captured(3).toInt();
        }
        return parts;
    }

    match = articleRx.match(key);
    if (match.hasMatch()) {
        parts.kind = RecordKeyKind::Article;
        parts.articleSn = match.captured(1);
        if (!match.captured(2).isEmpty()) {
            parts.hasRevision = true;
            parts.revisionNo = match.captured(2).toInt();
        }
        return parts;
    }

    match = sourceRx.match(key);
    if (match.hasMatch()) {
        parts.kind = RecordKeyKind::Source;
        parts.sourceUrl = match.captured(1);
        return parts;
    }

    return parts;
}

RecordKeyKind RecordKey::kind(const QString &key)
{
    return parse(key).kind;
}
