#include "parser/comment/2026_04_13/CommentFragmentParser.h"

#include <QRegularExpression>
#include <QTextDocumentFragment>
#include <QUrl>

namespace {
QDateTime parseDateTime(const QString &text)
{
    const QRegularExpression rx(QStringLiteral("(\\d{4}-\\d{2}-\\d{2} \\d{2}:\\d{2}:\\d{2})"));
    const QRegularExpressionMatch match = rx.match(text);
    if (!match.hasMatch()) {
        return QDateTime();
    }
    return QDateTime::fromString(match.captured(1), QStringLiteral("yyyy-MM-dd HH:mm:ss"));
}

QString mediaKindFromUrl(const QString &url)
{
    const QString lower = url.toLower();
    if (lower.contains(QStringLiteral(".gif"))) {
        return QStringLiteral("gif");
    }
    if (lower.contains(QStringLiteral(".mp4")) || lower.contains(QStringLiteral(".webm")) || lower.contains(QStringLiteral(".mov"))) {
        return QStringLiteral("video");
    }
    return QStringLiteral("media");
}

QString mediaTokenPrefix(const QString &kind)
{
    if (kind == QStringLiteral("gif")) {
        return QStringLiteral("COMMENT_GIF");
    }
    if (kind == QStringLiteral("video")) {
        return QStringLiteral("COMMENT_VIDEO");
    }
    return QStringLiteral("COMMENT_MEDIA");
}

void appendUniqueMedia(QList<CommentMediaRecord> *records, const CommentMediaRecord &record)
{
    if (records == nullptr) {
        return;
    }

    for (const CommentMediaRecord &existing : *records) {
        if (!record.canonicalUrl.isEmpty() && existing.canonicalUrl == record.canonicalUrl) {
            return;
        }
        if (!record.originalUrl.isEmpty() && existing.originalUrl == record.originalUrl) {
            return;
        }
    }

    records->append(record);
}
}

QString CommentFragmentParser::version()
{
    return QStringLiteral("2026.04.13-a");
}

QList<CommentDetailRecord> CommentFragmentParser::parse(const QString &boardCd,
                                                        const QString &articleSn,
                                                        const QString &canonicalUrl,
                                                        const QString &html)
{
    QList<CommentDetailRecord> records;
    const QList<QString> rows = splitRows(html);
    for (const QString &rowHtml : rows) {
        CommentDetailRecord row = parseRow(boardCd, articleSn, canonicalUrl, rowHtml);
        if (!row.commentSn.isEmpty()) {
            records.append(row);
        }
    }
    return records;
}

QList<QString> CommentFragmentParser::splitRows(const QString &html)
{
    QList<int> starts;
    const QRegularExpression marker(QStringLiteral(R"rx(<div[^>]*(?:data-role="comment-row"|class="[^"]*\bcomment[-_]row\b[^"]*")[^>]*>)rx"));
    QRegularExpressionMatchIterator it = marker.globalMatch(html);
    while (it.hasNext()) {
        starts.append(it.next().capturedStart());
    }

    QList<QString> rows;
    if (starts.isEmpty()) {
        return rows;
    }

    for (int i = 0; i < starts.size(); ++i) {
        const int begin = starts.at(i);
        const int end = (i + 1 < starts.size()) ? starts.at(i + 1) : html.size();
        if (end > begin) {
            rows.append(html.mid(begin, end - begin));
        }
    }
    return rows;
}

CommentDetailRecord CommentFragmentParser::parseRow(const QString &boardCd,
                                                    const QString &articleSn,
                                                    const QString &canonicalUrl,
                                                    const QString &rowHtml)
{
    CommentDetailRecord record;
    record.boardCd = boardCd;
    record.articleSn = articleSn;
    record.canonicalUrl = canonicalUrl;
    record.sourceUrl = canonicalUrl + QStringLiteral("?c=true");
    record.parserVersion = version();
    record.fetchedAt = QDateTime::currentDateTime();

    record.commentSn = extractFirst(rowHtml, QRegularExpression(QStringLiteral(R"rx(data-comment-sn="(\d+)")rx")));
    if (record.commentSn.isEmpty()) {
        record.commentSn = extractFirst(rowHtml, QRegularExpression(QStringLiteral(R"rx(id="setLikeCount_(\d+)")rx")));
    }
    if (record.commentSn.isEmpty()) {
        record.commentSn = extractFirst(rowHtml, QRegularExpression(QStringLiteral(R"rx(id="singo(?:Reason|Date)_(\d+)")rx")));
    }
    if (record.commentSn.isEmpty()) {
        record.commentSn = extractFirst(rowHtml, QRegularExpression(QStringLiteral(R"rx(ui\.singoActionReason\([^\)]*'?(\d+)'?\))rx")));
    }

    record.authorDisplay = stripHtml(extractFirst(
        rowHtml,
        QRegularExpression(QStringLiteral(
            R"rx(<(?:span|div)[^>]*class="[^"]*\b(?:nickname|nick|comment[-_]nick|comment[-_]author)\b[^"]*"[^>]*>(.*?)</(?:span|div)>)rx"),
            QRegularExpression::DotMatchesEverythingOption)));

    record.bodyHtml = extractDivBlock(rowHtml, QStringLiteral("comment_view"));
    if (record.bodyHtml.isEmpty()) {
        record.bodyHtml = extractDivBlock(rowHtml, QStringLiteral("comment_content"));
    }
    if (record.bodyHtml.isEmpty()) {
        record.bodyHtml = extractDivBlock(rowHtml, QStringLiteral("comment_body"));
    }

    const bool blockedRow = rowHtml.contains(QStringLiteral("blocked"), Qt::CaseInsensitive)
        || rowHtml.contains(QStringLiteral("삭제 되었습니다"))
        || rowHtml.contains(QStringLiteral("관리자에 의해 삭제되었습니다"));
    if (blockedRow && record.bodyHtml.isEmpty()) {
        const QString blockedText = stripHtml(rowHtml);
        record.bodyText = blockedText.isEmpty() ? QStringLiteral("삭제된 댓글") : blockedText;
        record.bodyHtml = QStringLiteral("<p>%1</p>").arg(record.bodyText.toHtmlEscaped());
        record.tombstone = true;
        record.tombstoneReason = record.bodyText;
    } else {
        record.bodyText = stripHtml(record.bodyHtml);
    }
    record.images = extractImages(record.bodyHtml);
    record.media = extractMedia(rowHtml, record.bodyHtml);

    const QString timestampBlock = stripHtml(extractFirst(
        rowHtml,
        QRegularExpression(QStringLiteral(R"rx(<(?:span|div)[^>]*class="[^"]*\b(?:timestamp|comment[_-]timestamp|comment[_-]time|time)\b[^"]*"[^>]*>(.*?)</(?:span|div)>)rx"),
                           QRegularExpression::DotMatchesEverythingOption)));
    record.createdAtText = timestampBlock;
    record.updatedAtText = QString();

    const int modifyPos = timestampBlock.indexOf(QStringLiteral("수정일:"));
    if (modifyPos >= 0) {
        record.createdAtText = timestampBlock.left(modifyPos).trimmed();
        record.updatedAtText = timestampBlock.mid(modifyPos).remove(QStringLiteral("수정일:")).trimmed();
    }

    record.createdAt = parseDateTime(record.createdAtText);
    record.updatedAt = parseDateTime(record.updatedAtText);
    return record;
}

QString CommentFragmentParser::extractFirst(const QString &html, const QRegularExpression &rx)
{
    const QRegularExpressionMatch match = rx.match(html);
    return match.hasMatch() ? match.captured(1).trimmed() : QString();
}

QString CommentFragmentParser::extractDivBlock(const QString &html, const QString &classNeedle)
{
    const int classPos = html.indexOf(classNeedle);
    if (classPos < 0) {
        return QString();
    }

    int start = html.lastIndexOf(QStringLiteral("<div"), classPos);
    if (start < 0) {
        return QString();
    }

    int openEnd = html.indexOf('>', start);
    if (openEnd < 0) {
        return QString();
    }

    int depth = 1;
    int cursor = openEnd + 1;
    while (depth > 0 && cursor < html.size()) {
        const int nextOpen = html.indexOf(QStringLiteral("<div"), cursor);
        const int nextClose = html.indexOf(QStringLiteral("</div>"), cursor);
        if (nextClose < 0) {
            return QString();
        }

        if (nextOpen >= 0 && nextOpen < nextClose) {
            ++depth;
            cursor = nextOpen + 4;
        } else {
            --depth;
            cursor = nextClose + 6;
        }
    }

    if (depth != 0) {
        return QString();
    }

    return html.mid(openEnd + 1, cursor - openEnd - 7);
}

QString CommentFragmentParser::stripHtml(const QString &html)
{
    return QTextDocumentFragment::fromHtml(html).toPlainText().simplified();
}

QString CommentFragmentParser::canonicalizeUrl(const QString &urlString)
{
    if (urlString.isEmpty()) {
        return QString();
    }

    QUrl url(urlString);
    if (url.isRelative()) {
        url = QUrl(QStringLiteral("https://www.clien.net")).resolved(url);
    }
    url.setQuery(QString());
    url.setFragment(QString());
    return url.toString();
}

QList<ArticleImageRecord> CommentFragmentParser::extractImages(const QString &bodyHtml)
{
    QList<ArticleImageRecord> images;
    const QRegularExpression imgRx(QStringLiteral(R"rx(<img[^>]+(?:data-original|src)="([^"]+)"[^>]*>)rx"),
                                   QRegularExpression::DotMatchesEverythingOption);
    QRegularExpressionMatchIterator it = imgRx.globalMatch(bodyHtml);
    int index = 1;
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        ArticleImageRecord image;
        image.originalUrl = match.captured(1).trimmed();
        image.canonicalUrl = canonicalizeUrl(image.originalUrl);
        image.token = QStringLiteral("[[COMMENT_IMAGE:%1]]").arg(index++, 3, 10, QChar('0'));
        images.append(image);
    }
    return images;
}

QList<CommentMediaRecord> CommentFragmentParser::extractMedia(const QString &rowHtml, const QString &bodyHtml)
{
    QList<CommentMediaRecord> records;

    const QRegularExpression videoTagRx(QStringLiteral(R"rx(<video[^>]*>.*?</video>)rx"),
                                        QRegularExpression::DotMatchesEverythingOption);
    QRegularExpressionMatchIterator videoIt = videoTagRx.globalMatch(bodyHtml);
    while (videoIt.hasNext()) {
        const QRegularExpressionMatch match = videoIt.next();
        const QString videoBlock = match.captured(0);
        CommentMediaRecord media;
        media.originalUrl = extractFirst(videoBlock,
                                         QRegularExpression(QStringLiteral(R"rx(<video[^>]*src="([^"]+)")rx"),
                                                            QRegularExpression::DotMatchesEverythingOption));
        if (media.originalUrl.isEmpty()) {
            media.originalUrl = extractFirst(videoBlock,
                                             QRegularExpression(QStringLiteral(R"rx(<source[^>]*src="([^"]+)")rx"),
                                                                QRegularExpression::DotMatchesEverythingOption));
        }
        media.posterUrl = extractFirst(videoBlock,
                                       QRegularExpression(QStringLiteral(R"rx(poster="([^"]+)")rx"),
                                                          QRegularExpression::DotMatchesEverythingOption));
        media.canonicalUrl = canonicalizeUrl(media.originalUrl);
        media.posterCanonicalUrl = canonicalizeUrl(media.posterUrl);
        media.mediaKind = mediaKindFromUrl(media.originalUrl);
        if (!media.originalUrl.isEmpty()) {
            appendUniqueMedia(&records, media);
        }
    }

    const QRegularExpression dataMediaRx(QStringLiteral(
        R"rx(<[^>]*data-comment-img-(?:mp4|src|video)="[^"]+"[^>]*>)rx"),
        QRegularExpression::DotMatchesEverythingOption);
    QRegularExpressionMatchIterator dataIt = dataMediaRx.globalMatch(rowHtml);
    while (dataIt.hasNext()) {
        const QRegularExpressionMatch match = dataIt.next();
        const QString tagHtml = match.captured(0);
        CommentMediaRecord media;
        media.originalUrl = extractFirst(tagHtml,
                                         QRegularExpression(QStringLiteral(R"rx(data-comment-img-(?:mp4|src|video)="([^"]+)")rx"),
                                                            QRegularExpression::DotMatchesEverythingOption));
        media.alternateUrl = extractFirst(tagHtml,
                                          QRegularExpression(QStringLiteral(R"rx(data-comment-img-original="([^"]*)")rx"),
                                                             QRegularExpression::DotMatchesEverythingOption));
        media.posterUrl = extractFirst(tagHtml,
                                       QRegularExpression(QStringLiteral(R"rx(data-comment-img-thumb="([^"]*)")rx"),
                                                          QRegularExpression::DotMatchesEverythingOption));
        media.canonicalUrl = canonicalizeUrl(media.originalUrl);
        media.alternateCanonicalUrl = canonicalizeUrl(media.alternateUrl);
        media.posterCanonicalUrl = canonicalizeUrl(media.posterUrl);
        media.mediaKind = tagHtml.toLower().contains(QStringLiteral(".gif"))
            || media.alternateUrl.toLower().contains(QStringLiteral(".gif"))
            ? QStringLiteral("gif")
            : mediaKindFromUrl(media.originalUrl);
        if (!media.originalUrl.isEmpty()) {
            appendUniqueMedia(&records, media);
        }
    }

    const QRegularExpression linkMediaRx(QStringLiteral(R"rx(<a[^>]+href="([^"]+\.(?:gif|mp4|webm|mov)(?:\?[^"]*)?)"[^>]*>)rx"),
                                         QRegularExpression::DotMatchesEverythingOption);
    QRegularExpressionMatchIterator linkIt = linkMediaRx.globalMatch(bodyHtml);
    while (linkIt.hasNext()) {
        const QRegularExpressionMatch match = linkIt.next();
        CommentMediaRecord media;
        media.originalUrl = match.captured(1).trimmed();
        media.canonicalUrl = canonicalizeUrl(media.originalUrl);
        media.mediaKind = mediaKindFromUrl(media.originalUrl);
        appendUniqueMedia(&records, media);
    }

    for (int i = 0; i < records.size(); ++i) {
        CommentMediaRecord &media = records[i];
        media.token = QStringLiteral("[[%1:%2]]")
                          .arg(mediaTokenPrefix(media.mediaKind))
                          .arg(i + 1, 3, 10, QChar('0'));
    }

    return records;
}
