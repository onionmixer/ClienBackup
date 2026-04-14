#include "parser/article/2026_04_13/ArticleDetailParser.h"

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
}

QString ArticleDetailParser::version()
{
    return QStringLiteral("2026.04.13-a");
}

ArticleDetailRecord ArticleDetailParser::parse(const QString &sourceUrl, const QString &html)
{
    ArticleDetailRecord record;
    record.sourceUrl = sourceUrl;
    record.parserVersion = version();
    record.fetchedAt = QDateTime::currentDateTime();

    record.title = extractInputValue(html, QStringLiteral("subject"));
    if (record.title.isEmpty()) {
        record.title = stripHtml(extractFirst(html, QRegularExpression(QStringLiteral(R"rx(<h3[^>]*class="[^"]*post_subject[^"]*"[^>]*>(.*?)</h3>)rx"),
                                                                       QRegularExpression::DotMatchesEverythingOption)));
    }

    record.bodyHtml = extractDivBlock(html, QStringLiteral("post_article"));
    record.bodyText = stripHtml(record.bodyHtml);
    record.authorDisplay = stripHtml(extractFirst(
        html,
        QRegularExpression(QStringLiteral(
            R"rx(<(?:span|div)[^>]*class="[^"]*\b(?:nickname|post_nickname)\b[^"]*"[^>]*>(.*?)</(?:span|div)>)rx"),
            QRegularExpression::DotMatchesEverythingOption)));
    if (record.authorDisplay.isEmpty()) {
        record.authorDisplay = stripHtml(extractFirst(
            html,
            QRegularExpression(QStringLiteral(
                R"rx(<div[^>]*class="[^"]*\bpost_contact\b[^"]*"[^>]*>.*?<span[^>]*>(.*?)</span>)rx"),
                QRegularExpression::DotMatchesEverythingOption)));
    }

    record.createdAtText = extractFirst(html,
                                        QRegularExpression(QStringLiteral(R"rx(<span[^>]*class="[^"]*view_count[^"]*\bdate\b[^"]*"[^>]*>(.*?)</span>)rx"),
                                                           QRegularExpression::DotMatchesEverythingOption));
    if (record.createdAtText.isEmpty()) {
        record.createdAtText = extractFirst(html,
                                            QRegularExpression(QStringLiteral(R"rx((\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}))rx")));
    }
    record.createdAtText = stripHtml(record.createdAtText);
    record.createdAt = parseDateTime(record.createdAtText);

    record.canonicalUrl = extractFirst(html,
                                       QRegularExpression(QStringLiteral(R"rx(<link[^>]*rel="canonical"[^>]*href="([^"]+)")rx")));
    if (record.canonicalUrl.isEmpty()) {
        record.canonicalUrl = canonicalizeUrl(sourceUrl);
    }

    const QRegularExpression articleRx(QStringLiteral(R"(/service/board/([^/?#]+)/(\d+))"));
    const QRegularExpressionMatch idMatch = articleRx.match(record.canonicalUrl);
    if (idMatch.hasMatch()) {
        record.boardCd = idMatch.captured(1);
        record.articleSn = idMatch.captured(2);
    }

    record.images = extractImages(record.bodyHtml);
    record.commentCountExpected = extractCommentCountExpected(html);
    record.detailCommentRowsObserved = extractCommentRowCountObserved(html);
    return record;
}

QString ArticleDetailParser::extractInputValue(const QString &html, const QString &inputId)
{
    const QString pattern = QStringLiteral(R"rx(<input[^>]*id="%1"[^>]*value="([^"]*)")rx").arg(QRegularExpression::escape(inputId));
    return extractFirst(html, QRegularExpression(pattern));
}

QString ArticleDetailParser::extractDivBlock(const QString &html, const QString &classNeedle)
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

QString ArticleDetailParser::extractFirst(const QString &html, const QRegularExpression &rx)
{
    const QRegularExpressionMatch match = rx.match(html);
    return match.hasMatch() ? match.captured(1).trimmed() : QString();
}

QString ArticleDetailParser::stripHtml(const QString &html)
{
    return QTextDocumentFragment::fromHtml(html).toPlainText().simplified();
}

QString ArticleDetailParser::canonicalizeUrl(const QString &urlString)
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

int ArticleDetailParser::parseCountText(const QString &text)
{
    bool ok = false;
    QString normalized = text;
    const int value = normalized.remove(QLatin1Char(',')).toInt(&ok);
    if (!ok || value < 0) {
        return -1;
    }
    return value;
}

int ArticleDetailParser::extractCommentCountExpected(const QString &html)
{
    const QList<QRegularExpression> patterns = {
        QRegularExpression(QStringLiteral(R"rx(data-comment-count="(\d+)")rx")),
        QRegularExpression(QStringLiteral(R"rx(id="commentCount"[^>]*value="(\d+)"|value="(\d+)"[^>]*id="commentCount")rx")),
        QRegularExpression(QStringLiteral(R"rx(data-role="comment-total-count"[^>]*>([0-9][0-9,]*)<)rx"),
                           QRegularExpression::DotMatchesEverythingOption),
        QRegularExpression(QStringLiteral(R"rx(class="[^"]*(?:comment_count|post_comment|comment-count)[^"]*"[^>]*>.*?([0-9][0-9,]*).{0,120}<)rx"),
                           QRegularExpression::DotMatchesEverythingOption),
        QRegularExpression(QStringLiteral(R"rx(댓글.{0,64}?([0-9][0-9,]*))rx"),
                           QRegularExpression::DotMatchesEverythingOption)
    };

    for (const QRegularExpression &rx : patterns) {
        const QRegularExpressionMatch match = rx.match(html);
        if (!match.hasMatch()) {
            continue;
        }

        QString capturedCount;
        const int lastCapturedIndex = match.lastCapturedIndex();
        for (int i = 1; i <= lastCapturedIndex; ++i) {
            const QString candidate = match.captured(i).trimmed();
            if (!candidate.isEmpty()) {
                capturedCount = candidate;
                break;
            }
        }

        if (capturedCount.isEmpty()) {
            continue;
        }

        const int count = parseCountText(capturedCount);
        if (count >= 0) {
            return count;
        }
    }

    return -1;
}

int ArticleDetailParser::extractCommentRowCountObserved(const QString &html)
{
    const QRegularExpression marker(QStringLiteral(R"rx(data-role="comment-row"|class="[^"]*\bcomment-row\b[^"]*")rx"));
    QRegularExpressionMatchIterator it = marker.globalMatch(html);
    int count = 0;
    while (it.hasNext()) {
        it.next();
        ++count;
    }
    return count > 0 ? count : -1;
}

QList<ArticleImageRecord> ArticleDetailParser::extractImages(const QString &bodyHtml)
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
        image.token = QStringLiteral("[[IMAGE:%1]]").arg(index++, 3, 10, QChar('0'));
        images.append(image);
    }
    return images;
}
