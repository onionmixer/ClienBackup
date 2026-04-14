#include "parser/mypage/2026_04_13/MyArticleParser.h"

#include <QRegularExpression>
#include <QTextDocumentFragment>
#include <QUrl>

namespace {
QDateTime parseTimestamp(const QString &text)
{
    const QRegularExpression rx(QStringLiteral("(\\d{4}-\\d{2}-\\d{2} \\d{2}:\\d{2}:\\d{2})"));
    const QRegularExpressionMatch match = rx.match(text);
    if (!match.hasMatch()) {
        return QDateTime();
    }

    return QDateTime::fromString(match.captured(1), QStringLiteral("yyyy-MM-dd HH:mm:ss"));
}

QString extractFirst(const QString &source, const QRegularExpression &rx)
{
    const QRegularExpressionMatch match = rx.match(source);
    return match.hasMatch() ? match.captured(1).trimmed() : QString();
}

QString extractAuthorDisplay(const QString &rowHtml)
{
    QString author = extractFirst(
        rowHtml,
        QRegularExpression(QStringLiteral(
            R"rx(<div[^>]*class="[^"]*\blist_author\b[^"]*"[^>]*>(.*?)</div>)rx"),
            QRegularExpression::DotMatchesEverythingOption));
    if (author.isEmpty()) {
        author = extractFirst(
            rowHtml,
            QRegularExpression(QStringLiteral(
                R"rx(<span[^>]*class="[^"]*\bnickname\b[^"]*"[^>]*>(.*?)</span>)rx"),
                QRegularExpression::DotMatchesEverythingOption));
    }
    return QTextDocumentFragment::fromHtml(author).toPlainText().simplified();
}
}

QString MyArticleParser::version()
{
    return QStringLiteral("2026.04.13-a");
}

SeedPageSnapshot MyArticleParser::parsePage(SeedPageType type, int pageNo, const QString &html)
{
    SeedPageSnapshot page;
    page.parserVersion = version();
    page.type = type;
    page.pageNo = pageNo;

    const QList<QString> rows = splitRows(html);
    for (const QString &rowHtml : rows) {
        SeedRowRecord row = parseRow(type, rowHtml);
        if (!row.title.isEmpty() || !row.sourceUrl.isEmpty() || !row.articleSn.isEmpty()) {
            page.entries.append(row);
        }
    }

    page.entryCount = page.entries.size();

    const QRegularExpression pagingRx(QStringLiteral("paging\\.getMyArticle\\('direct',\\s*(\\d+)\\)"));
    QRegularExpressionMatchIterator it = pagingRx.globalMatch(html);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        page.lastPageNo = qMax(page.lastPageNo, match.captured(1).toInt());
    }
    page.hasNextPage = page.lastPageNo > pageNo;

    return page;
}

QList<QString> MyArticleParser::splitRows(const QString &html)
{
    QList<int> starts;
    const QRegularExpression marker(QStringLiteral(R"(<div[^>]*class="[^"]*\blist_item\b[^"]*\bmyArticle\b[^"]*\bsymph_row\b[^"]*"[^>]*>)"));
    QRegularExpressionMatchIterator it = marker.globalMatch(html);
    while (it.hasNext()) {
        starts.append(it.next().capturedStart());
    }

    QList<QString> rows;
    if (starts.isEmpty()) {
        return rows;
    }

    int listEnd = html.indexOf(QStringLiteral("<div class=\"paging\""));
    if (listEnd < 0) {
        listEnd = html.indexOf(QStringLiteral("<script"));
    }
    if (listEnd < 0) {
        listEnd = html.size();
    }

    for (int i = 0; i < starts.size(); ++i) {
        const int begin = starts.at(i);
        const int end = (i + 1 < starts.size()) ? starts.at(i + 1) : listEnd;
        if (end > begin) {
            rows.append(html.mid(begin, end - begin));
        }
    }

    return rows;
}

SeedRowRecord MyArticleParser::parseRow(SeedPageType type, const QString &rowHtml)
{
    SeedRowRecord row;
    row.type = type;

    const QRegularExpression linkRx(QStringLiteral(R"rx(<a[^>]+href="([^"]+)"[^>]*>(.*?)</a>)rx"),
                                    QRegularExpression::DotMatchesEverythingOption);
    QRegularExpressionMatchIterator linkIt = linkRx.globalMatch(rowHtml);

    QString selectedHref;
    QString selectedInnerHtml;
    while (linkIt.hasNext()) {
        const QRegularExpressionMatch match = linkIt.next();
        const QString href = match.captured(1).trimmed();
        if (href.startsWith(QStringLiteral("/service/board/"))
            || href.startsWith(QStringLiteral("https://www.clien.net/service/board/"))
            || href == QStringLiteral("#")) {
            selectedHref = href;
            selectedInnerHtml = match.captured(2);
            break;
        }
    }

    row.sourceUrl = selectedHref;
    row.missingHref = selectedHref == QStringLiteral("#");
    row.title = stripHtml(selectedInnerHtml);
    row.authorDisplay = extractAuthorDisplay(rowHtml);
    row.timestampText = extractFirst(rowHtml,
                                     QRegularExpression(QStringLiteral(R"((\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}))")));
    row.createdAt = parseTimestamp(row.timestampText);

    if (row.sourceUrl.contains(QStringLiteral("/service/board/delete/view/"))) {
        row.tombstone = true;
    }

    row.canonicalUrl = canonicalizeUrl(row.sourceUrl);

    const QRegularExpression articleRx(QStringLiteral(R"(/service/board/([^/?#]+)/(\d+))"));
    const QRegularExpression deleteRx(QStringLiteral(R"(/service/board/delete/view/([^/?#]+)/(\d+))"));
    QRegularExpressionMatch idMatch = articleRx.match(row.sourceUrl);
    if (!idMatch.hasMatch()) {
        idMatch = deleteRx.match(row.sourceUrl);
    }
    if (idMatch.hasMatch()) {
        row.boardCd = idMatch.captured(1);
        row.articleSn = idMatch.captured(2);
    }

    const QRegularExpression commentRx(QStringLiteral(R"(#(\d+))"));
    const QRegularExpressionMatch commentMatch = commentRx.match(row.sourceUrl);
    if (commentMatch.hasMatch()) {
        row.commentSn = commentMatch.captured(1);
    }

    if (row.title.isEmpty()) {
        row.title = stripHtml(rowHtml);
    }

    return row;
}

QString MyArticleParser::stripHtml(const QString &html)
{
    return QTextDocumentFragment::fromHtml(html).toPlainText().simplified();
}

QString MyArticleParser::canonicalizeUrl(const QString &urlString)
{
    if (urlString.isEmpty() || urlString == QStringLiteral("#")) {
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
