#include "parser/article/2026_04_13/ArticleDetailParser.h"
#include "parser/comment/2026_04_13/CommentFragmentParser.h"
#include "parser/mypage/2026_04_13/MyArticleParser.h"
#include "core/RecordKey.h"
#include "core/StorageManager.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDirIterator>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

namespace {
QString fixturePath(const QString &name)
{
    const QStringList candidates = {
        QStringLiteral(TESTS_SOURCE_DIR) + QStringLiteral("/tests/fixtures/") + name,
        QDir::currentPath() + QStringLiteral("/tests/fixtures/") + name,
        QDir::currentPath() + QStringLiteral("/../tests/fixtures/") + name
    };

    for (const QString &candidate : candidates) {
        if (QFile::exists(candidate)) {
            return candidate;
        }
    }
    return QString();
}

QString readFixture(const QString &name)
{
    const QString path = fixturePath(name);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return QString();
    }
    return QString::fromUtf8(file.readAll());
}
}

class ParserTests : public QObject
{
    Q_OBJECT

private slots:
    void parseMyArticleArticles();
    void parseMyArticleComments();
    void parseArticleDetail();
    void parseArticleDetailCommentCountFromHiddenInput();
    void parseCommentFragment();
    void parseCommentFragmentLegacyMarkers();
    void parseCommentFragmentBlockedRows();
    void writeManifestAndSchemaVersion();
    void fallbackToReadOnlyForFutureSchema();
    void fallbackToReadOnlyForFutureBackupRootVersion();
    void saveTombstoneRevisions();
    void archiveFixtureFiles();
    void resetBackupData();
    void summarizeProgressCounts();
    void saveAndResumeSeedCursor();
    void seedUpsertPreservesTerminalCommentJob();
    void seedUpsertPreservesFailedCommentPayloadReason();
    void verifyLocalBackupSkipsFailedCommentRepairForEmptyFragmentReason();
    void retryFailedJobsRespectsReasonPolicy();
    void browseThreadCommentsByArticleUsesLatestRevision();
    void verifyLocalBackup();
};

void ParserTests::parseMyArticleArticles()
{
    const QString html = readFixture(QStringLiteral("mypage_articles_sample.html"));
    QVERIFY2(!html.isEmpty(), "fixture missing");

    const SeedPageSnapshot page = MyArticleParser::parsePage(SeedPageType::Articles, 0, html);
    QCOMPARE(page.parserVersion, QStringLiteral("2026.04.13-a"));
    QCOMPARE(page.entryCount, 2);
    QCOMPARE(page.lastPageNo, 3);
    QVERIFY(page.hasNextPage);
    QCOMPARE(page.entries.at(0).articleSn, QStringLiteral("19100001"));
    QCOMPARE(page.entries.at(0).boardCd, QStringLiteral("park"));
    QCOMPARE(page.entries.at(0).title, QStringLiteral("테스트 게시글 제목 1"));
    QCOMPARE(page.entries.at(0).authorDisplay, QStringLiteral("onionmixer"));
    QCOMPARE(page.entries.at(1).articleSn, QStringLiteral("19100002"));
    QVERIFY(page.entries.at(1).tombstone);
}

void ParserTests::parseMyArticleComments()
{
    const QString html = readFixture(QStringLiteral("mypage_comments_sample.html"));
    QVERIFY2(!html.isEmpty(), "fixture missing");

    const SeedPageSnapshot page = MyArticleParser::parsePage(SeedPageType::Comments, 0, html);
    QCOMPARE(page.entryCount, 2);
    QCOMPARE(page.entries.at(0).articleSn, QStringLiteral("19100001"));
    QCOMPARE(page.entries.at(0).commentSn, QStringLiteral("15050001"));
    QCOMPARE(page.entries.at(0).authorDisplay, QStringLiteral("onionmixer"));
    QCOMPARE(page.entries.at(1).missingHref, true);
}

void ParserTests::parseArticleDetail()
{
    const QString html = readFixture(QStringLiteral("article_detail_sample.html"));
    QVERIFY2(!html.isEmpty(), "fixture missing");

    const ArticleDetailRecord article = ArticleDetailParser::parse(
        QStringLiteral("https://www.clien.net/service/board/park/19100001"), html);

    QCOMPARE(article.parserVersion, QStringLiteral("2026.04.13-a"));
    QCOMPARE(article.articleSn, QStringLiteral("19100001"));
    QCOMPARE(article.boardCd, QStringLiteral("park"));
    QCOMPARE(article.title, QStringLiteral("샘플 상세 제목"));
    QCOMPARE(article.authorDisplay, QStringLiteral("onionmixer"));
    QCOMPARE(article.createdAtText, QStringLiteral("2026-04-13 13:14:15"));
    QCOMPARE(article.images.size(), 2);
    QCOMPARE(article.images.at(0).token, QStringLiteral("[[IMAGE:001]]"));
    QCOMPARE(article.images.at(1).canonicalUrl, QStringLiteral("https://cdn.example.com/image2.png"));
    QCOMPARE(article.commentCountExpected, 12);
    QCOMPARE(article.detailCommentRowsObserved, -1);
    QVERIFY(article.bodyText.contains(QStringLiteral("첫 문단입니다.")));
}

void ParserTests::parseArticleDetailCommentCountFromHiddenInput()
{
    const QString html = QStringLiteral(R"raw(
        <html>
          <head>
            <link rel="canonical" href="https://www.clien.net/service/board/park/7669788" />
          </head>
          <body>
            <input type="hidden" value="0" id="commentCount" />
            <div class="post_comment">
              <div class="comment_head" id="comment-point">
                <a href="#comment_write_point"><i class="fa fa-commenting"></i> 댓글 • [<strong>0</strong>]</a>
              </div>
            </div>
            <div class="post_article">내용</div>
          </body>
        </html>
    )raw");

    const ArticleDetailRecord article = ArticleDetailParser::parse(
        QStringLiteral("https://www.clien.net/service/board/park/7669788"), html);

    QCOMPARE(article.articleSn, QStringLiteral("7669788"));
    QCOMPARE(article.boardCd, QStringLiteral("park"));
    QCOMPARE(article.commentCountExpected, 0);
}

void ParserTests::parseCommentFragment()
{
    const QString html = readFixture(QStringLiteral("comment_fragment_sample.html"));
    QVERIFY2(!html.isEmpty(), "fixture missing");

    const QList<CommentDetailRecord> comments = CommentFragmentParser::parse(
        QStringLiteral("park"),
        QStringLiteral("19100001"),
        QStringLiteral("https://www.clien.net/service/board/park/19100001"),
        html);

    QCOMPARE(comments.size(), 2);
    QCOMPARE(comments.at(0).commentSn, QStringLiteral("15050001"));
    QCOMPARE(comments.at(0).authorDisplay, QStringLiteral("firstUser"));
    QCOMPARE(comments.at(0).createdAtText, QStringLiteral("2026-04-13 09:25:20"));
    QCOMPARE(comments.at(1).commentSn, QStringLiteral("15050002"));
    QCOMPARE(comments.at(1).authorDisplay, QStringLiteral("secondUser"));
    QCOMPARE(comments.at(1).updatedAtText, QStringLiteral("2026-04-13 09:27:21"));
    QVERIFY(comments.at(1).bodyText.contains(QStringLiteral("두 번째 댓글 본문")));
    QCOMPARE(comments.at(1).images.size(), 1);
    QCOMPARE(comments.at(1).images.at(0).token, QStringLiteral("[[COMMENT_IMAGE:001]]"));
    QCOMPARE(comments.at(1).images.at(0).canonicalUrl, QStringLiteral("https://cdn.example.com/comment-image.png"));
    QCOMPARE(comments.at(1).media.size(), 2);
    QCOMPARE(comments.at(1).media.at(0).token, QStringLiteral("[[COMMENT_VIDEO:001]]"));
    QCOMPARE(comments.at(1).media.at(0).canonicalUrl, QStringLiteral("https://cdn.example.com/comment-video.mp4"));
    QCOMPARE(comments.at(1).media.at(0).posterCanonicalUrl, QStringLiteral("https://cdn.example.com/comment-video-poster.jpg"));
    QCOMPARE(comments.at(1).media.at(1).token, QStringLiteral("[[COMMENT_GIF:002]]"));
    QCOMPARE(comments.at(1).media.at(1).canonicalUrl, QStringLiteral("https://cdn.example.com/comment-gif.mp4"));
    QCOMPARE(comments.at(1).media.at(1).alternateCanonicalUrl, QStringLiteral("https://cdn.example.com/comment-gif.gif"));
    QCOMPARE(comments.at(1).media.at(1).posterCanonicalUrl, QStringLiteral("https://cdn.example.com/comment-gif-thumb.jpg"));
}

void ParserTests::parseCommentFragmentLegacyMarkers()
{
    const QString html = QStringLiteral(R"raw(
<div class="comment_row" data-comment-sn="15059991">
  <div class="comment_author"><span class="nick">legacyUser</span></div>
  <div class="comment_content">
    <p>레거시 댓글 본문</p>
  </div>
  <div class="comment_time">2026-04-15 02:30:19</div>
</div>
)raw");

    const QList<CommentDetailRecord> comments = CommentFragmentParser::parse(
        QStringLiteral("park"),
        QStringLiteral("19990001"),
        QStringLiteral("https://www.clien.net/service/board/park/19990001"),
        html);

    QCOMPARE(comments.size(), 1);
    QCOMPARE(comments.at(0).commentSn, QStringLiteral("15059991"));
    QCOMPARE(comments.at(0).authorDisplay, QStringLiteral("legacyUser"));
    QCOMPARE(comments.at(0).createdAtText, QStringLiteral("2026-04-15 02:30:19"));
    QVERIFY(comments.at(0).bodyText.contains(QStringLiteral("레거시 댓글 본문")));
}

void ParserTests::parseCommentFragmentBlockedRows()
{
    const QString html = QStringLiteral(R"raw(
<div class="comment_row blocked re" data-role="comment-row">
  <button class="button_info" data-toggle="dropdown" onclick="ui.singoActionReason('', '106709631')">
    <span class="fa fa-info-circle"></span>
  </button>
  <div class="dropdown-menu singo_info">
    <div class="singo_item">
      <div class="singo_title">사유</div>
      <div class="singo_comments" data-role="singo-reason" id="singoReason_106709631">-</div>
    </div>
  </div>
  <span>관리자에 의해 삭제되었습니다.</span>
</div>
)raw");

    const QList<CommentDetailRecord> comments = CommentFragmentParser::parse(
        QStringLiteral("park"),
        QStringLiteral("19990002"),
        QStringLiteral("https://www.clien.net/service/board/park/19990002"),
        html);

    QCOMPARE(comments.size(), 1);
    QCOMPARE(comments.at(0).commentSn, QStringLiteral("106709631"));
    QVERIFY(comments.at(0).tombstone);
    QVERIFY(comments.at(0).bodyText.contains(QStringLiteral("관리자에 의해 삭제되었습니다")));
}

void ParserTests::writeManifestAndSchemaVersion()
{
    QCoreApplication::setApplicationVersion(QStringLiteral("0.1.0-test"));

    QTemporaryDir tempDir;
    QVERIFY2(tempDir.isValid(), "temporary directory missing");

    BackupSettings settings;
    settings.backupRoot = tempDir.path();
    settings.boardCd = QStringLiteral("park");

    int schemaVersion = 0;
    {
        StorageManager storage;
        storage.applySettings(settings);
        QVERIFY(storage.initializeDatabase());

        QFile manifestFile(storage.manifestPath());
        QVERIFY(manifestFile.open(QIODevice::ReadOnly));
        const QJsonDocument manifestDoc = QJsonDocument::fromJson(manifestFile.readAll());
        QVERIFY(manifestDoc.isObject());
        const QJsonObject manifest = manifestDoc.object();
        QCOMPARE(manifest.value(QStringLiteral("backup_root_version")).toString(), QStringLiteral("2026.04.13-c"));
        QCOMPARE(manifest.value(QStringLiteral("app_version")).toString(), QStringLiteral("0.1.0-test"));
        QCOMPARE(manifest.value(QStringLiteral("default_article_parser_version")).toString(), ArticleDetailParser::version());
        QCOMPARE(manifest.value(QStringLiteral("default_comment_parser_version")).toString(), CommentFragmentParser::version());
        QVERIFY(!manifest.value(QStringLiteral("created_at")).toString().isEmpty());
        QVERIFY(!manifest.value(QStringLiteral("last_updated_at")).toString().isEmpty());
        QVERIFY(manifest.value(QStringLiteral("settings")).isObject());

        const QString connectionName = QStringLiteral("parser_test_manifest_check");
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
            db.setDatabaseName(storage.dbPath());
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("PRAGMA user_version")));
            QVERIFY(query.next());
            schemaVersion = query.value(0).toInt();
            QCOMPARE(manifest.value(QStringLiteral("schema_version")).toInt(), schemaVersion);
            db.close();
        }
        QSqlDatabase::removeDatabase(connectionName);
    }

    QVERIFY(schemaVersion >= 3);
}

void ParserTests::fallbackToReadOnlyForFutureSchema()
{
    QTemporaryDir tempDir;
    QVERIFY2(tempDir.isValid(), "temporary directory missing");

    const QString dbFilePath = tempDir.path() + QStringLiteral("/state/backup.db");
    QVERIFY(QDir().mkpath(tempDir.path() + QStringLiteral("/state")));

    const QString connectionName = QStringLiteral("parser_test_future_schema_writer");
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        db.setDatabaseName(dbFilePath);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("PRAGMA user_version=999")));
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);

    BackupSettings settings;
    settings.backupRoot = tempDir.path();

    StorageManager storage;
    storage.applySettings(settings);
    QVERIFY(storage.isReadOnly());
    QVERIFY(storage.storageIssue().contains(QStringLiteral("schema version")));
    QVERIFY(storage.initializeDatabase());
    QVERIFY(storage.isReadOnly());
    QCOMPARE(storage.storageModeSummary().startsWith(QStringLiteral("read-only")), true);
}

void ParserTests::fallbackToReadOnlyForFutureBackupRootVersion()
{
    QTemporaryDir tempDir;
    QVERIFY2(tempDir.isValid(), "temporary directory missing");
    QVERIFY(QDir().mkpath(tempDir.path() + QStringLiteral("/state")));

    const QString dbFilePath = tempDir.path() + QStringLiteral("/state/backup.db");
    const QString manifestFilePath = tempDir.path() + QStringLiteral("/manifest.json");

    const QString connectionName = QStringLiteral("parser_test_future_root_version_writer");
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        db.setDatabaseName(dbFilePath);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("PRAGMA user_version=3")));
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);

    QFile manifestFile(manifestFilePath);
    QVERIFY(manifestFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
    manifestFile.write(QByteArrayLiteral("{\n")
                       + QByteArrayLiteral("  \"backup_root_version\": \"2099.01.01-z\",\n")
                       + QByteArrayLiteral("  \"created_at\": \"2026-04-13T00:00:00.000\"\n")
                       + QByteArrayLiteral("}\n"));
    manifestFile.close();

    BackupSettings settings;
    settings.backupRoot = tempDir.path();

    StorageManager storage;
    storage.applySettings(settings);
    QVERIFY(storage.isReadOnly());
    QVERIFY(storage.storageIssue().contains(QStringLiteral("backup root version")));
    QVERIFY(storage.initializeDatabase());
    QVERIFY(storage.isReadOnly());
    QCOMPARE(storage.storageModeSummary().startsWith(QStringLiteral("read-only")), true);
}

void ParserTests::saveTombstoneRevisions()
{
    QTemporaryDir tempDir;
    QVERIFY2(tempDir.isValid(), "temporary directory missing");

    BackupSettings settings;
    settings.backupRoot = tempDir.path();

    StorageManager storage;
    storage.applySettings(settings);
    QVERIFY(storage.initializeDatabase());

    SeedPageSnapshot articleSeed;
    articleSeed.parserVersion = QStringLiteral("test-seed");
    articleSeed.type = SeedPageType::Articles;
    articleSeed.pageNo = 0;
    {
        SeedRowRecord row;
        row.type = SeedPageType::Articles;
        row.boardCd = QStringLiteral("park");
        row.articleSn = QStringLiteral("19199991");
        row.title = QStringLiteral("삭제된 게시글");
        row.sourceUrl = QStringLiteral("https://www.clien.net/service/board/delete/view/park/19199991");
        row.canonicalUrl = QStringLiteral("https://www.clien.net/service/board/park/19199991");
        row.timestampText = QStringLiteral("2026-04-13 10:00:00");
        row.createdAt = QDateTime::fromString(QStringLiteral("2026-04-13T10:00:00.000"), Qt::ISODateWithMs);
        row.tombstone = true;
        articleSeed.entries.append(row);
    }
    articleSeed.entryCount = articleSeed.entries.size();
    QVERIFY(storage.upsertSeedPage(articleSeed));

    SeedPageSnapshot outOfScopeArticleSeed;
    outOfScopeArticleSeed.parserVersion = QStringLiteral("test-seed");
    outOfScopeArticleSeed.type = SeedPageType::Articles;
    outOfScopeArticleSeed.pageNo = 0;
    {
        SeedRowRecord row;
        row.type = SeedPageType::Articles;
        row.boardCd = QStringLiteral("news");
        row.articleSn = QStringLiteral("29110001");
        row.title = QStringLiteral("out of scope article");
        row.sourceUrl = QStringLiteral("https://www.clien.net/service/board/news/29110001");
        row.canonicalUrl = row.sourceUrl;
        outOfScopeArticleSeed.entries.append(row);
    }
    outOfScopeArticleSeed.entryCount = outOfScopeArticleSeed.entries.size();
    QVERIFY(storage.upsertSeedPage(outOfScopeArticleSeed));

    ArticleDetailRecord articleDetail;
    articleDetail.articleSn = QStringLiteral("19199991");
    articleDetail.boardCd = QStringLiteral("park");
    articleDetail.title = QStringLiteral("삭제된 게시글");
    articleDetail.sourceUrl = QStringLiteral("https://www.clien.net/service/board/delete/view/park/19199991");
    articleDetail.canonicalUrl = QStringLiteral("https://www.clien.net/service/board/park/19199991");
    articleDetail.parserVersion = QStringLiteral("2026.04.13-a+tombstone");
    articleDetail.createdAtText = QStringLiteral("2026-04-13 10:00:00");
    articleDetail.createdAt = QDateTime::fromString(QStringLiteral("2026-04-13T10:00:00.000"), Qt::ISODateWithMs);
    articleDetail.fetchedAt = QDateTime::currentDateTime();
    articleDetail.tombstone = true;
    articleDetail.tombstoneReason = QStringLiteral("접근이 금지되었습니다.");
    int articleRevision = 0;
    QVERIFY(storage.saveArticleRevision(articleDetail, &articleRevision, 1));
    QCOMPARE(articleRevision, 1);

    const BrowseRecord articleBrowse = storage.browseRecord(RecordKey::article(QStringLiteral("19199991")));
    QCOMPARE(articleBrowse.statusText, QStringLiteral("tombstone"));
    QCOMPARE(articleBrowse.jobStatus, QStringLiteral("tombstone"));
    QVERIFY(QFile::exists(articleBrowse.localJsonPath));
    QVERIFY(QFile::exists(articleBrowse.localHtmlPath));

    QFile articleJsonFile(articleBrowse.localJsonPath);
    QVERIFY(articleJsonFile.open(QIODevice::ReadOnly));
    const QJsonObject articleJson = QJsonDocument::fromJson(articleJsonFile.readAll()).object();
    QCOMPARE(articleJson.value(QStringLiteral("tombstone")).toBool(), true);
    QCOMPARE(articleJson.value(QStringLiteral("tombstone_reason")).toString(), QStringLiteral("접근이 금지되었습니다."));

    SeedPageSnapshot commentSeed;
    commentSeed.parserVersion = QStringLiteral("test-seed");
    commentSeed.type = SeedPageType::Comments;
    commentSeed.pageNo = 0;
    {
        SeedRowRecord row;
        row.type = SeedPageType::Comments;
        row.boardCd = QStringLiteral("park");
        row.articleSn = QStringLiteral("19199991");
        row.commentSn = QStringLiteral("15099991");
        row.sourceUrl = QStringLiteral("https://www.clien.net/service/board/park/19199991?c=true#15099991");
        row.canonicalUrl = QStringLiteral("https://www.clien.net/service/board/park/19199991");
        row.timestampText = QStringLiteral("2026-04-13 10:05:00");
        row.createdAt = QDateTime::fromString(QStringLiteral("2026-04-13T10:05:00.000"), Qt::ISODateWithMs);
        row.tombstone = true;
        row.missingHref = true;
        commentSeed.entries.append(row);
    }
    commentSeed.entryCount = commentSeed.entries.size();
    QVERIFY(storage.upsertSeedPage(commentSeed));

    CommentDetailRecord commentDetail;
    commentDetail.articleSn = QStringLiteral("19199991");
    commentDetail.commentSn = QStringLiteral("15099991");
    commentDetail.boardCd = QStringLiteral("park");
    commentDetail.sourceUrl = QStringLiteral("https://www.clien.net/service/board/park/19199991?c=true#15099991");
    commentDetail.canonicalUrl = QStringLiteral("https://www.clien.net/service/board/park/19199991");
    commentDetail.parserVersion = QStringLiteral("2026.04.13-a+tombstone");
    commentDetail.createdAtText = QStringLiteral("2026-04-13 10:05:00");
    commentDetail.createdAt = QDateTime::fromString(QStringLiteral("2026-04-13T10:05:00.000"), Qt::ISODateWithMs);
    commentDetail.fetchedAt = QDateTime::currentDateTime();
    commentDetail.tombstone = true;
    commentDetail.tombstoneReason = QStringLiteral("댓글 fragment 가 비어 있고 seed 상태가 tombstone/missing_href 임");
    int commentRevision = 0;
    QVERIFY(storage.saveCommentRevision(commentDetail, &commentRevision));
    QCOMPARE(commentRevision, 1);

    const BrowseRecord commentBrowse = storage.browseRecord(RecordKey::comment(QStringLiteral("19199991"), QStringLiteral("15099991")));
    QCOMPARE(commentBrowse.statusText, QStringLiteral("tombstone"));
    QCOMPARE(commentBrowse.jobStatus, QStringLiteral("tombstone"));
    QVERIFY(QFile::exists(commentBrowse.localJsonPath));
    QVERIFY(QFile::exists(commentBrowse.localHtmlPath));

    QFile commentJsonFile(commentBrowse.localJsonPath);
    QVERIFY(commentJsonFile.open(QIODevice::ReadOnly));
    const QJsonObject commentJson = QJsonDocument::fromJson(commentJsonFile.readAll()).object();
    QCOMPARE(commentJson.value(QStringLiteral("tombstone")).toBool(), true);
    QVERIFY(!commentJson.value(QStringLiteral("tombstone_reason")).toString().isEmpty());
}

void ParserTests::archiveFixtureFiles()
{
    QTemporaryDir tempDir;
    QVERIFY2(tempDir.isValid(), "temporary directory missing");

    BackupSettings settings;
    settings.backupRoot = tempDir.path();

    StorageManager storage;
    storage.applySettings(settings);
    QVERIFY(storage.initializeDatabase());
    QVERIFY(storage.archiveFixture(QStringLiteral("comment_fragment"),
                                   QStringLiteral("https://www.clien.net/service/board/park/19100001/comment?order=date&po=0&ps=999999"),
                                   ResponseClass::CommentFragment,
                                   QStringLiteral("<div class=\"comment-row\" data-author-id=\"secret\"><span>182.12.34.56</span><span>user@example.com</span></div>"),
                                   QStringLiteral("2026.04.13-a"),
                                   QStringLiteral("archive test")));

    const QDir root(storage.fixturesRootPath());
    QVERIFY(root.exists());

    QString metaPath;
    QString bodyPath;
    QDirIterator it(root.absolutePath(), QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        if (path.endsWith(QStringLiteral("/meta.json"))) {
            metaPath = path;
        } else if (path.endsWith(QStringLiteral("/body.html"))) {
            bodyPath = path;
        }
    }

    QVERIFY(!metaPath.isEmpty());
    QVERIFY(!bodyPath.isEmpty());

    QFile metaFile(metaPath);
    QVERIFY(metaFile.open(QIODevice::ReadOnly));
    const QJsonObject meta = QJsonDocument::fromJson(metaFile.readAll()).object();
    QCOMPARE(meta.value(QStringLiteral("source")).toString(), QStringLiteral("comment_fragment"));
    QCOMPARE(meta.value(QStringLiteral("response_class")).toString(), QStringLiteral("comment_fragment"));
    QCOMPARE(meta.value(QStringLiteral("expected_parser_version")).toString(), QStringLiteral("2026.04.13-a"));
    QCOMPARE(meta.value(QStringLiteral("sanitized")).toBool(), true);

    QFile bodyFile(bodyPath);
    QVERIFY(bodyFile.open(QIODevice::ReadOnly));
    const QString body = QString::fromUtf8(bodyFile.readAll());
    QVERIFY(body.contains(QStringLiteral("masked-author")));
    QVERIFY(body.contains(QStringLiteral("0.0.0.0")));
    QVERIFY(body.contains(QStringLiteral("user@example.invalid")));
}

void ParserTests::resetBackupData()
{
    QTemporaryDir tempDir;
    QVERIFY2(tempDir.isValid(), "temporary directory missing");

    BackupSettings settings;
    settings.backupRoot = tempDir.path();

    StorageManager storage;
    storage.applySettings(settings);
    QVERIFY(storage.initializeDatabase());

    ProgressSnapshot snapshot;
    snapshot.phaseName = QStringLiteral("article_backup");
    snapshot.currentEntity = RecordKey::article(QStringLiteral("19100001"));
    snapshot.doneCount = 3;
    QVERIFY(storage.saveProgressSnapshot(snapshot));

    ResumeState resumeState;
    resumeState.lastStopReason = QStringLiteral("user_stop");
    resumeState.resumeSummary = QStringLiteral("테스트 재개 상태");
    QVERIFY(storage.saveResumeState(resumeState));
    QVERIFY(storage.appendLogEvent(QStringLiteral("article"), QStringLiteral("info"), QStringLiteral("test log")));
    QVERIFY(storage.archiveFixture(QStringLiteral("article_detail"),
                                   QStringLiteral("https://www.clien.net/service/board/park/19100001"),
                                   ResponseClass::NormalHtml,
                                   QStringLiteral("<div>fixture body</div>"),
                                   QStringLiteral("2026.04.13-a")));

    const QString articleDummyPath = tempDir.path() + QStringLiteral("/articles/19100001/rev_0001/dummy.txt");
    QVERIFY(QDir().mkpath(QFileInfo(articleDummyPath).absolutePath()));
    QFile dummyFile(articleDummyPath);
    QVERIFY(dummyFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
    dummyFile.write("dummy");
    dummyFile.close();

    QVERIFY(QFile::exists(storage.dbPath()));
    QVERIFY(QFile::exists(storage.manifestPath()));
    QVERIFY(QFile::exists(storage.progressSnapshotPath()));
    QVERIFY(QFile::exists(storage.resumeStatePath()));
    QVERIFY(QFile::exists(storage.requestLogPath()));
    QVERIFY(QFile::exists(articleDummyPath));

    const QStringList fixtureEntriesBefore = QDir(storage.fixturesRootPath()).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    QVERIFY(!fixtureEntriesBefore.isEmpty());

    QVERIFY(storage.resetBackupData());
    QVERIFY(!storage.isReadOnly());
    QCOMPARE(storage.storageModeSummary(), QStringLiteral("read-write"));

    QVERIFY(QFile::exists(storage.dbPath()));
    QVERIFY(QFile::exists(storage.manifestPath()));
    QVERIFY(!QFile::exists(storage.progressSnapshotPath()));
    QVERIFY(!QFile::exists(storage.resumeStatePath()));
    QVERIFY(!QFile::exists(storage.requestLogPath()));
    QVERIFY(!QFile::exists(storage.errorLogPath()));
    QVERIFY(!QFile::exists(articleDummyPath));

    const QDir fixturesRoot(storage.fixturesRootPath());
    QVERIFY(!fixturesRoot.exists() || fixturesRoot.entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());

    ProgressSnapshot restoredSnapshot;
    QVERIFY(!storage.loadProgressSnapshot(&restoredSnapshot));
    ResumeState restoredResumeState;
    QVERIFY(!storage.loadResumeState(&restoredResumeState));

    QFile manifestFile(storage.manifestPath());
    QVERIFY(manifestFile.open(QIODevice::ReadOnly));
    const QJsonObject manifest = QJsonDocument::fromJson(manifestFile.readAll()).object();
    QCOMPARE(manifest.value(QStringLiteral("backup_root_version")).toString(), QStringLiteral("2026.04.13-c"));
    QCOMPARE(manifest.value(QStringLiteral("schema_version")).toInt(), 4);
}

void ParserTests::summarizeProgressCounts()
{
    QTemporaryDir tempDir;
    QVERIFY2(tempDir.isValid(), "temporary directory missing");

    BackupSettings settings;
    settings.backupRoot = tempDir.path();

    StorageManager storage;
    storage.applySettings(settings);
    QVERIFY(storage.initializeDatabase());

    SeedPageSnapshot articleSeed;
    articleSeed.parserVersion = QStringLiteral("test-seed");
    articleSeed.type = SeedPageType::Articles;
    articleSeed.pageNo = 0;
    for (int i = 0; i < 2; ++i) {
        SeedRowRecord row;
        row.type = SeedPageType::Articles;
        row.boardCd = QStringLiteral("park");
        row.articleSn = QStringLiteral("1911000%1").arg(i + 1);
        row.title = QStringLiteral("article %1").arg(i + 1);
        row.sourceUrl = QStringLiteral("https://www.clien.net/service/board/park/%1").arg(row.articleSn);
        row.canonicalUrl = row.sourceUrl;
        articleSeed.entries.append(row);
    }
    articleSeed.entryCount = articleSeed.entries.size();
    QVERIFY(storage.upsertSeedPage(articleSeed));

    SeedPageSnapshot legacyCommentSeed;
    legacyCommentSeed.parserVersion = QStringLiteral("legacy-seed");
    legacyCommentSeed.type = SeedPageType::Comments;
    legacyCommentSeed.pageNo = 0;
    {
        SeedRowRecord row;
        row.type = SeedPageType::Comments;
        row.boardCd = QStringLiteral("park");
        row.articleSn = QStringLiteral("19110001");
        row.commentSn = QStringLiteral("15010001");
        row.title = QStringLiteral("legacy own comment");
        row.sourceUrl = QStringLiteral("https://www.clien.net/service/board/park/19110001?c=true#15010001");
        row.canonicalUrl = QStringLiteral("https://www.clien.net/service/board/park/19110001");
        legacyCommentSeed.entries.append(row);
    }
    legacyCommentSeed.entryCount = legacyCommentSeed.entries.size();
    QVERIFY(storage.upsertSeedPage(legacyCommentSeed));

    QVERIFY(storage.setJobStatus(QStringLiteral("article"), RecordKey::article(QStringLiteral("19110001")), QStringLiteral("done")));
    QVERIFY(storage.setJobStatus(QStringLiteral("article"), RecordKey::article(QStringLiteral("19110002")), QStringLiteral("running")));
    QVERIFY(storage.setJobStatus(QStringLiteral("comment"), RecordKey::article(QStringLiteral("19110001")), QStringLiteral("retry_wait")));
    QVERIFY(storage.setJobStatus(QStringLiteral("comment"), RecordKey::article(QStringLiteral("19110002")), QStringLiteral("queued")));

    const ProgressCountsSummary counts = storage.progressCounts();
    QCOMPARE(counts.discovered, 4);
    QCOMPARE(counts.queued, 1);
    QCOMPARE(counts.running, 1);
    QCOMPARE(counts.retryWait, 1);
    QCOMPARE(counts.done, 1);
    QCOMPARE(counts.failed, 0);
    QCOMPARE(counts.tombstone, 0);

    const QList<BrowseRecord> articles = storage.browseRecords(QStringLiteral("article"), QString());
    for (const BrowseRecord &article : articles) {
        QCOMPARE(article.boardCd, QStringLiteral("park"));
    }

    QVERIFY(storage.cleanupLegacyOwnCommentSeedData());
    const QList<BrowseRecord> comments = storage.browseRecords(QStringLiteral("comment"), QString());
    QVERIFY(comments.isEmpty());

    const QList<JobQueueRecord> jobs = storage.recentJobs(20, false);
    for (const JobQueueRecord &job : jobs) {
        QVERIFY2(!(job.jobType == QStringLiteral("comment") && job.entityKey.startsWith(QStringLiteral("comment:"))),
                 "legacy own-comment job should be removed");
    }
}

void ParserTests::saveAndResumeSeedCursor()
{
    QTemporaryDir tempDir;
    QVERIFY2(tempDir.isValid(), "temporary directory missing");

    BackupSettings settings;
    settings.backupRoot = tempDir.path();

    StorageManager storage;
    storage.applySettings(settings);
    QVERIFY(storage.initializeDatabase());

    QVERIFY(storage.saveCrawlState(QStringLiteral("seed/articles/next_page_no"), QStringLiteral("3")));
    QVERIFY(storage.saveCrawlState(QStringLiteral("seed/articles/last_page_no"), QStringLiteral("7")));
    QVERIFY(storage.saveCrawlState(QStringLiteral("seed/articles/discovered_count"), QStringLiteral("90")));

    QVERIFY(storage.hasIncompleteSeedAnalysis());
    QCOMPARE(storage.nextSeedAnalysisPageNo(), 3);
    QCOMPARE(storage.lastSeedAnalysisPageNo(), 7);
    QCOMPARE(storage.loadCrawlState(QStringLiteral("seed/articles/discovered_count")), QStringLiteral("90"));

    QVERIFY(storage.clearCrawlState(QStringLiteral("seed/articles/next_page_no")));
    QVERIFY(storage.clearCrawlState(QStringLiteral("seed/articles/last_page_no")));
    QVERIFY(storage.clearCrawlState(QStringLiteral("seed/articles/discovered_count")));

    QVERIFY(!storage.hasIncompleteSeedAnalysis());
    QCOMPARE(storage.nextSeedAnalysisPageNo(), 0);
    QCOMPARE(storage.lastSeedAnalysisPageNo(), 0);
}

void ParserTests::seedUpsertPreservesTerminalCommentJob()
{
    QTemporaryDir tempDir;
    QVERIFY2(tempDir.isValid(), "temporary directory missing");

    BackupSettings settings;
    settings.backupRoot = tempDir.path();
    settings.boardCd = QStringLiteral("park");

    StorageManager storage;
    storage.applySettings(settings);
    QVERIFY(storage.initializeDatabase());

    SeedPageSnapshot page;
    page.parserVersion = QStringLiteral("2026.04.13-a");
    page.type = SeedPageType::Articles;
    page.pageNo = 0;

    SeedRowRecord row;
    row.type = SeedPageType::Articles;
    row.boardCd = QStringLiteral("park");
    row.articleSn = QStringLiteral("19120001");
    row.title = QStringLiteral("terminal status preserve");
    row.sourceUrl = QStringLiteral("https://www.clien.net/service/board/park/19120001");
    row.canonicalUrl = row.sourceUrl;
    page.entries.append(row);
    page.entryCount = page.entries.size();

    QVERIFY(storage.upsertSeedPage(page));

    const QString recordKey = RecordKey::article(QStringLiteral("19120001"));
    QVERIFY(storage.setJobStatus(QStringLiteral("comment"),
                                 recordKey,
                                 QStringLiteral("done"),
                                 QStringLiteral(R"({"seed":"first"})")));

    QVERIFY(storage.upsertSeedPage(page));

    const QString connectionName = QStringLiteral("parser_test_seed_terminal_preserve");
    QString status;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        db.setDatabaseName(storage.dbPath());
        QVERIFY(db.open());
        QSqlQuery query(db);
        query.prepare(QStringLiteral("SELECT status FROM job_queue WHERE job_type='comment' AND entity_key=:entity_key"));
        query.bindValue(QStringLiteral(":entity_key"), recordKey);
        QVERIFY(query.exec());
        QVERIFY(query.next());
        status = query.value(0).toString();
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);

    QCOMPARE(status, QStringLiteral("done"));
}

void ParserTests::seedUpsertPreservesFailedCommentPayloadReason()
{
    QTemporaryDir tempDir;
    QVERIFY2(tempDir.isValid(), "temporary directory missing");

    BackupSettings settings;
    settings.backupRoot = tempDir.path();
    settings.boardCd = QStringLiteral("park");

    StorageManager storage;
    storage.applySettings(settings);
    QVERIFY(storage.initializeDatabase());

    SeedPageSnapshot page;
    page.parserVersion = QStringLiteral("2026.04.13-a");
    page.type = SeedPageType::Articles;
    page.pageNo = 0;

    SeedRowRecord row;
    row.type = SeedPageType::Articles;
    row.boardCd = QStringLiteral("park");
    row.articleSn = QStringLiteral("19120002");
    row.title = QStringLiteral("failed payload preserve");
    row.sourceUrl = QStringLiteral("https://www.clien.net/service/board/park/19120002");
    row.canonicalUrl = row.sourceUrl;
    page.entries.append(row);
    page.entryCount = page.entries.size();

    QVERIFY(storage.upsertSeedPage(page));

    const QString recordKey = RecordKey::article(QStringLiteral("19120002"));
    const QString failedPayload = QStringLiteral(R"({"last_failure_reason":"missing_comment_json","message":"fixture"})");
    QVERIFY(storage.setJobStatus(QStringLiteral("comment"),
                                 recordKey,
                                 QStringLiteral("failed"),
                                 failedPayload));

    QVERIFY(storage.upsertSeedPage(page));

    const QString connectionName = QStringLiteral("parser_test_seed_failed_payload_preserve");
    QString status;
    QString payload;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        db.setDatabaseName(storage.dbPath());
        QVERIFY(db.open());
        QSqlQuery query(db);
        query.prepare(QStringLiteral("SELECT status, payload_json FROM job_queue WHERE job_type='comment' AND entity_key=:entity_key"));
        query.bindValue(QStringLiteral(":entity_key"), recordKey);
        QVERIFY(query.exec());
        QVERIFY(query.next());
        status = query.value(0).toString();
        payload = query.value(1).toString();
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);

    QCOMPARE(status, QStringLiteral("failed"));
    QVERIFY(payload.contains(QStringLiteral("\"last_failure_reason\":\"missing_comment_json\"")));
}

void ParserTests::verifyLocalBackupSkipsFailedCommentRepairForEmptyFragmentReason()
{
    QTemporaryDir tempDir;
    QVERIFY2(tempDir.isValid(), "temporary directory missing");

    BackupSettings settings;
    settings.backupRoot = tempDir.path();
    settings.boardCd = QStringLiteral("park");

    StorageManager storage;
    storage.applySettings(settings);
    QVERIFY(storage.initializeDatabase());

    SeedPageSnapshot page;
    page.parserVersion = QStringLiteral("2026.04.13-a");
    page.type = SeedPageType::Articles;
    page.pageNo = 0;

    SeedRowRecord row;
    row.type = SeedPageType::Articles;
    row.boardCd = QStringLiteral("park");
    row.articleSn = QStringLiteral("19130001");
    row.title = QStringLiteral("failed repair suppression");
    row.sourceUrl = QStringLiteral("https://www.clien.net/service/board/park/19130001");
    row.canonicalUrl = row.sourceUrl;
    page.entries.append(row);
    page.entryCount = page.entries.size();
    QVERIFY(storage.upsertSeedPage(page));

    const QString recordKey = RecordKey::article(QStringLiteral("19130001"));
    QVERIFY(storage.setJobStatus(QStringLiteral("article"), recordKey, QStringLiteral("queued"), QStringLiteral("{}")));
    QVERIFY(storage.setJobStatus(QStringLiteral("comment"),
                                 recordKey,
                                 QStringLiteral("failed"),
                                 QStringLiteral(R"({"last_failure_reason":"empty_comment_fragment_abnormal"})")));

    const BackupVerificationReport report = storage.verifyLocalBackup(true);
    QVERIFY(!report.repairCommentThreadKeys.contains(recordKey));

    const QString connectionName = QStringLiteral("parser_test_verify_failed_comment_skip");
    QString status;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        db.setDatabaseName(storage.dbPath());
        QVERIFY(db.open());
        QSqlQuery query(db);
        query.prepare(QStringLiteral("SELECT status FROM job_queue WHERE job_type='comment' AND entity_key=:entity_key"));
        query.bindValue(QStringLiteral(":entity_key"), recordKey);
        QVERIFY(query.exec());
        QVERIFY(query.next());
        status = query.value(0).toString();
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);

    QCOMPARE(status, QStringLiteral("failed"));
}

void ParserTests::retryFailedJobsRespectsReasonPolicy()
{
    QTemporaryDir tempDir;
    QVERIFY2(tempDir.isValid(), "temporary directory missing");

    BackupSettings settings;
    settings.backupRoot = tempDir.path();
    settings.boardCd = QStringLiteral("park");

    StorageManager storage;
    storage.applySettings(settings);
    QVERIFY(storage.initializeDatabase());

    SeedPageSnapshot page;
    page.parserVersion = QStringLiteral("2026.04.13-a");
    page.type = SeedPageType::Articles;
    page.pageNo = 0;
    {
        SeedRowRecord row;
        row.type = SeedPageType::Articles;
        row.boardCd = QStringLiteral("park");
        row.articleSn = QStringLiteral("19140001");
        row.title = QStringLiteral("failed retry article 1");
        row.sourceUrl = QStringLiteral("https://www.clien.net/service/board/park/19140001");
        row.canonicalUrl = row.sourceUrl;
        page.entries.append(row);
    }
    {
        SeedRowRecord row;
        row.type = SeedPageType::Articles;
        row.boardCd = QStringLiteral("park");
        row.articleSn = QStringLiteral("19140002");
        row.title = QStringLiteral("failed retry article 2");
        row.sourceUrl = QStringLiteral("https://www.clien.net/service/board/park/19140002");
        row.canonicalUrl = row.sourceUrl;
        page.entries.append(row);
    }
    {
        SeedRowRecord row;
        row.type = SeedPageType::Articles;
        row.boardCd = QStringLiteral("park");
        row.articleSn = QStringLiteral("19140003");
        row.title = QStringLiteral("failed retry article 3");
        row.sourceUrl = QStringLiteral("https://www.clien.net/service/board/park/19140003");
        row.canonicalUrl = row.sourceUrl;
        page.entries.append(row);
    }
    page.entryCount = page.entries.size();
    QVERIFY(storage.upsertSeedPage(page));

    ArticleDetailRecord article;
    article.articleSn = QStringLiteral("19140001");
    article.boardCd = QStringLiteral("park");
    article.title = QStringLiteral("failed retry article 1");
    article.sourceUrl = QStringLiteral("https://www.clien.net/service/board/park/19140001");
    article.canonicalUrl = article.sourceUrl;
    article.parserVersion = QStringLiteral("2026.04.13-a");
    article.createdAt = QDateTime::currentDateTime();
    article.fetchedAt = QDateTime::currentDateTime();
    article.bodyHtml = QStringLiteral("<p>본문</p>");
    article.bodyText = QStringLiteral("본문");
    int articleRevisionNo = 0;
    QVERIFY(storage.saveArticleRevision(article, &articleRevisionNo));

    const QString key1 = RecordKey::article(QStringLiteral("19140001"));
    const QString key2 = RecordKey::article(QStringLiteral("19140002"));
    const QString key3 = RecordKey::article(QStringLiteral("19140003"));

    QVERIFY(storage.setJobStatus(QStringLiteral("article"),
                                 key1,
                                 QStringLiteral("failed"),
                                 QStringLiteral(R"({"last_failure_reason":"article_fetch_failed"})")));
    QVERIFY(storage.setJobStatus(QStringLiteral("comment"),
                                 key1,
                                 QStringLiteral("failed"),
                                 QStringLiteral(R"({"last_failure_reason":"empty_comment_fragment_abnormal"})")));
    QVERIFY(storage.setJobStatus(QStringLiteral("comment"),
                                 key2,
                                 QStringLiteral("failed"),
                                 QStringLiteral(R"({"last_failure_reason":"missing_comment_json"})")));
    QVERIFY(storage.setJobStatus(QStringLiteral("comment"),
                                 key3,
                                 QStringLiteral("failed"),
                                 QString()));

    const FailedRetryResult retryResult = storage.retryFailedJobs(true);
    QCOMPARE(retryResult.foundFailedCount, 4);
    QCOMPARE(retryResult.requeuedArticleCount, 1);
    QCOMPARE(retryResult.requeuedCommentCount, 3);
    QCOMPARE(retryResult.skippedCount, 0);
    QVERIFY(retryResult.requeuedArticleKeys.contains(key1));
    QVERIFY(retryResult.requeuedCommentKeys.contains(key1));
    QVERIFY(retryResult.requeuedCommentKeys.contains(key2));
    QVERIFY(retryResult.requeuedCommentKeys.contains(key3));

    const QString connectionName = QStringLiteral("parser_test_retry_failed_policy");
    QString articleStatus;
    QString articlePayload;
    QString commentStatus1;
    QString commentStatus2;
    QString commentPayload2;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        db.setDatabaseName(storage.dbPath());
        QVERIFY(db.open());

        QSqlQuery query(db);
        query.prepare(QStringLiteral("SELECT status, payload_json FROM job_queue WHERE job_type='article' AND entity_key=:entity_key"));
        query.bindValue(QStringLiteral(":entity_key"), key1);
        QVERIFY(query.exec());
        QVERIFY(query.next());
        articleStatus = query.value(0).toString();
        articlePayload = query.value(1).toString();

        query.prepare(QStringLiteral("SELECT status FROM job_queue WHERE job_type='comment' AND entity_key=:entity_key"));
        query.bindValue(QStringLiteral(":entity_key"), key1);
        QVERIFY(query.exec());
        QVERIFY(query.next());
        commentStatus1 = query.value(0).toString();

        query.prepare(QStringLiteral("SELECT status, payload_json FROM job_queue WHERE job_type='comment' AND entity_key=:entity_key"));
        query.bindValue(QStringLiteral(":entity_key"), key2);
        QVERIFY(query.exec());
        QVERIFY(query.next());
        commentStatus2 = query.value(0).toString();
        commentPayload2 = query.value(1).toString();
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);

    QCOMPARE(articleStatus, QStringLiteral("queued"));
    QCOMPARE(commentStatus1, QStringLiteral("queued"));
    QCOMPARE(commentStatus2, QStringLiteral("queued"));
    QVERIFY(articlePayload.contains(QStringLiteral("\"manual_retry_requested\":true")));
    QVERIFY(commentPayload2.contains(QStringLiteral("\"manual_retry_source\":\"failed_retry_button\"")));
}

void ParserTests::browseThreadCommentsByArticleUsesLatestRevision()
{
    QTemporaryDir tempDir;
    QVERIFY2(tempDir.isValid(), "temporary directory missing");

    BackupSettings settings;
    settings.backupRoot = tempDir.path();
    settings.boardCd = QStringLiteral("park");

    StorageManager storage;
    storage.applySettings(settings);
    QVERIFY(storage.initializeDatabase());

    SeedPageSnapshot page;
    page.parserVersion = QStringLiteral("2026.04.13-a");
    page.type = SeedPageType::Articles;
    page.pageNo = 0;
    {
        SeedRowRecord row;
        row.type = SeedPageType::Articles;
        row.title = QStringLiteral("댓글 조회 검증용 글");
        row.authorDisplay = QStringLiteral("onionmixer");
        row.sourceUrl = QStringLiteral("https://www.clien.net/service/board/park/19110001");
        row.canonicalUrl = row.sourceUrl;
        row.boardCd = QStringLiteral("park");
        row.articleSn = QStringLiteral("19110001");
        row.timestampText = QStringLiteral("2026-04-14 10:00:00");
        row.createdAt = QDateTime::fromString(QStringLiteral("2026-04-14T10:00:00"), Qt::ISODate);
        page.entries.append(row);
    }
    page.entryCount = page.entries.size();
    QVERIFY(storage.upsertSeedPage(page));

    ArticleDetailRecord article;
    article.articleSn = QStringLiteral("19110001");
    article.boardCd = QStringLiteral("park");
    article.title = QStringLiteral("댓글 조회 검증용 글");
    article.authorDisplay = QStringLiteral("onionmixer");
    article.sourceUrl = QStringLiteral("https://www.clien.net/service/board/park/19110001");
    article.canonicalUrl = article.sourceUrl;
    article.parserVersion = QStringLiteral("2026.04.13-a");
    article.createdAtText = QStringLiteral("2026-04-14 10:00:00");
    article.createdAt = QDateTime::fromString(QStringLiteral("2026-04-14T10:00:00"), Qt::ISODate);
    article.fetchedAt = QDateTime::currentDateTime();
    article.bodyHtml = QStringLiteral("<p>본문</p>");
    article.bodyText = QStringLiteral("본문");
    int articleRevisionNo = 0;
    QVERIFY(storage.saveArticleRevision(article, &articleRevisionNo));

    CommentDetailRecord commentA;
    commentA.articleSn = QStringLiteral("19110001");
    commentA.commentSn = QStringLiteral("15050010");
    commentA.boardCd = QStringLiteral("park");
    commentA.authorDisplay = QStringLiteral("alpha");
    commentA.sourceUrl = QStringLiteral("https://www.clien.net/service/board/park/19110001?c=true#15050010");
    commentA.canonicalUrl = QStringLiteral("https://www.clien.net/service/board/park/19110001");
    commentA.parserVersion = QStringLiteral("2026.04.13-a");
    commentA.createdAtText = QStringLiteral("2026-04-14 10:05:00");
    commentA.updatedAtText = QStringLiteral("-");
    commentA.createdAt = QDateTime::fromString(QStringLiteral("2026-04-14T10:05:00"), Qt::ISODate);
    commentA.fetchedAt = QDateTime::currentDateTime();
    commentA.bodyHtml = QStringLiteral("<p>A</p>");
    commentA.bodyText = QStringLiteral("first comment");
    int commentRevisionNo = 0;
    QVERIFY(storage.saveCommentRevision(commentA, &commentRevisionNo));
    QCOMPARE(commentRevisionNo, 1);

    CommentDetailRecord commentBv1;
    commentBv1.articleSn = QStringLiteral("19110001");
    commentBv1.commentSn = QStringLiteral("15050020");
    commentBv1.boardCd = QStringLiteral("park");
    commentBv1.authorDisplay = QStringLiteral("beta-old");
    commentBv1.sourceUrl = QStringLiteral("https://www.clien.net/service/board/park/19110001?c=true#15050020");
    commentBv1.canonicalUrl = QStringLiteral("https://www.clien.net/service/board/park/19110001");
    commentBv1.parserVersion = QStringLiteral("2026.04.13-a");
    commentBv1.createdAtText = QStringLiteral("2026-04-14 10:10:00");
    commentBv1.updatedAtText = QStringLiteral("-");
    commentBv1.createdAt = QDateTime::fromString(QStringLiteral("2026-04-14T10:10:00"), Qt::ISODate);
    commentBv1.fetchedAt = QDateTime::currentDateTime();
    commentBv1.bodyHtml = QStringLiteral("<p>B1</p>");
    commentBv1.bodyText = QStringLiteral("second comment old");
    QVERIFY(storage.saveCommentRevision(commentBv1, &commentRevisionNo));
    QCOMPARE(commentRevisionNo, 1);

    CommentDetailRecord commentBv2 = commentBv1;
    commentBv2.authorDisplay = QStringLiteral("beta-new");
    commentBv2.updatedAtText = QStringLiteral("2026-04-14 10:12:00");
    commentBv2.updatedAt = QDateTime::fromString(QStringLiteral("2026-04-14T10:12:00"), Qt::ISODate);
    commentBv2.fetchedAt = QDateTime::currentDateTime().addSecs(5);
    commentBv2.bodyHtml = QStringLiteral("<p>B2</p>");
    commentBv2.bodyText = QStringLiteral("second comment new");
    QVERIFY(storage.saveCommentRevision(commentBv2, &commentRevisionNo));
    QCOMPARE(commentRevisionNo, 2);

    const QList<BrowseRecord> ascRows = storage.browseThreadCommentsByArticle(QStringLiteral("19110001"), QStringLiteral("created_asc"));
    QCOMPARE(ascRows.size(), 2);
    QCOMPARE(ascRows.at(0).commentSn, QStringLiteral("15050010"));
    QCOMPARE(ascRows.at(1).commentSn, QStringLiteral("15050020"));
    QCOMPARE(ascRows.at(1).currentRevisionNo, 2);
    QCOMPARE(ascRows.at(1).latestRevisionNo, 2);
    QCOMPARE(ascRows.at(1).authorDisplay, QStringLiteral("beta-new"));
    QCOMPARE(ascRows.at(1).bodyText, QStringLiteral("second comment new"));

    const QList<BrowseRecord> descRows = storage.browseThreadCommentsByArticle(QStringLiteral("19110001"), QStringLiteral("created_desc"));
    QCOMPARE(descRows.size(), 2);
    QCOMPARE(descRows.at(0).commentSn, QStringLiteral("15050020"));
    QCOMPARE(descRows.at(1).commentSn, QStringLiteral("15050010"));
}

void ParserTests::verifyLocalBackup()
{
    QTemporaryDir tempDir;
    QVERIFY2(tempDir.isValid(), "temporary directory missing");

    BackupSettings settings;
    settings.backupRoot = tempDir.path();
    settings.boardCd = QStringLiteral("park");

    StorageManager storage;
    storage.applySettings(settings);
    QVERIFY(storage.initializeDatabase());

    SeedPageSnapshot page;
    page.parserVersion = QStringLiteral("2026.04.13-a");
    page.type = SeedPageType::Articles;
    page.pageNo = 0;
    {
        SeedRowRecord row;
        row.type = SeedPageType::Articles;
        row.title = QStringLiteral("검증용 글");
        row.authorDisplay = QStringLiteral("onionmixer");
        row.sourceUrl = QStringLiteral("https://www.clien.net/service/board/park/19100001");
        row.canonicalUrl = row.sourceUrl;
        row.boardCd = QStringLiteral("park");
        row.articleSn = QStringLiteral("19100001");
        row.timestampText = QStringLiteral("2026-04-14 10:00:00");
        row.createdAt = QDateTime::fromString(QStringLiteral("2026-04-14T10:00:00"), Qt::ISODate);
        page.entries.append(row);
    }
    page.entryCount = page.entries.size();
    QVERIFY(storage.upsertSeedPage(page));

    ArticleDetailRecord article;
    article.articleSn = QStringLiteral("19100001");
    article.boardCd = QStringLiteral("park");
    article.title = QStringLiteral("검증용 글");
    article.authorDisplay = QStringLiteral("onionmixer");
    article.sourceUrl = QStringLiteral("https://www.clien.net/service/board/park/19100001");
    article.canonicalUrl = article.sourceUrl;
    article.parserVersion = QStringLiteral("2026.04.13-a");
    article.createdAtText = QStringLiteral("2026-04-14 10:00:00");
    article.createdAt = QDateTime::fromString(QStringLiteral("2026-04-14T10:00:00"), Qt::ISODate);
    article.fetchedAt = QDateTime::currentDateTime();
    article.bodyHtml = QStringLiteral("<p>본문</p>");
    article.bodyText = QStringLiteral("본문");
    int articleRevisionNo = 0;
    QVERIFY(storage.saveArticleRevision(article, &articleRevisionNo));

    CommentDetailRecord comment;
    comment.articleSn = QStringLiteral("19100001");
    comment.commentSn = QStringLiteral("15050001");
    comment.boardCd = QStringLiteral("park");
    comment.authorDisplay = QStringLiteral("replyUser");
    comment.sourceUrl = QStringLiteral("https://www.clien.net/service/board/park/19100001?c=true#15050001");
    comment.canonicalUrl = QStringLiteral("https://www.clien.net/service/board/park/19100001");
    comment.parserVersion = QStringLiteral("2026.04.13-a");
    comment.createdAtText = QStringLiteral("2026-04-14 10:05:00");
    comment.updatedAtText = QStringLiteral("-");
    comment.createdAt = QDateTime::fromString(QStringLiteral("2026-04-14T10:05:00"), Qt::ISODate);
    comment.fetchedAt = QDateTime::currentDateTime();
    comment.bodyHtml = QStringLiteral("<p>댓글</p>");
    comment.bodyText = QStringLiteral("댓글");
    int commentRevisionNo = 0;
    QVERIFY(storage.saveCommentRevision(comment, &commentRevisionNo));

    QVERIFY(storage.setJobStatus(QStringLiteral("comment"),
                                 RecordKey::article(QStringLiteral("19100001")),
                                 QStringLiteral("done"),
                                 QStringLiteral("{\"verified\":true}")));

    BackupVerificationReport report = storage.verifyLocalBackup();
    QCOMPARE(report.errorCount, 0);
    QCOMPARE(report.missingFileCount, 0);
    QVERIFY(report.checkedFileCount > 0);
    QVERIFY(!report.reportPath.isEmpty());

    const BrowseRecord articleBrowse = storage.browseRecord(RecordKey::article(QStringLiteral("19100001")));
    QVERIFY(!articleBrowse.localHtmlPath.isEmpty());
    QVERIFY(QFile::remove(articleBrowse.localHtmlPath));

    report = storage.verifyLocalBackup();
    QVERIFY(report.errorCount > 0);
    QVERIFY(report.missingFileCount > 0);

    report = storage.verifyLocalBackup(true);
    QVERIFY(report.appliedToQueue);
    QVERIFY(report.repairArticleKeys.contains(RecordKey::article(QStringLiteral("19100001"))));
    QVERIFY(storage.pendingJobCount(QStringLiteral("article")) > 0);
    const QList<JobQueueRecord> jobs = storage.recentJobs(10, true);
    QVERIFY(!jobs.isEmpty());
}

QTEST_APPLESS_MAIN(ParserTests)

#include "ParserTests.moc"
