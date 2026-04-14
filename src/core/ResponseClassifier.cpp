#include "core/ResponseClassifier.h"

#include <QRegularExpression>

ResponseClassification ResponseClassifier::classify(const QString &url, int statusCode, const QString &body)
{
    ResponseClassification result;
    const QString trimmed = body.trimmed();
    const QString lowered = body.toLower();
    const bool articleMarkers = hasArticleMarkers(body);

    if (trimmed.isEmpty() || (trimmed.size() <= 8 && !trimmed.contains(QLatin1Char('<')))) {
        result.responseClass = ResponseClass::EmptyFragment;
        result.tombstoneCandidate = url.contains(QStringLiteral("/comment"));
        result.reasonCode = result.tombstoneCandidate
            ? QStringLiteral("empty_comment_fragment")
            : QStringLiteral("empty_body");
        return result;
    }

    if (body.contains(QStringLiteral("content_serviceError")) || body.contains(QStringLiteral("body class=\"error\""))
        || body.contains(QStringLiteral("body class='error'"))) {
        result.errorTitle = extractFirst(body, QStringLiteral(R"rx(<[^>]*class="[^"]*\berror_title\b[^"]*"[^>]*>(.*?)</[^>]+>)rx"));
        if (result.errorTitle.isEmpty()) {
            result.errorTitle = extractFirst(body, QStringLiteral(R"rx(<[^>]*class='[^']*\berror_title\b[^']*'[^>]*>(.*?)</[^>]+>)rx"));
        }
        result.errorInfo = extractFirst(body, QStringLiteral(R"rx(<[^>]*class="[^"]*\berror_info\b[^"]*"[^>]*>(.*?)</[^>]+>)rx"));
        if (result.errorInfo.isEmpty()) {
            result.errorInfo = extractFirst(body, QStringLiteral(R"rx(<[^>]*class='[^']*\berror_info\b[^']*'[^>]*>(.*?)</[^>]+>)rx"));
        }

        if (result.errorTitle.contains(QStringLiteral("접근이 금지되었습니다"))) {
            result.responseClass = ResponseClass::ForbiddenErrorPage;
            result.tombstoneCandidate = (statusCode == 400) || url.contains(QStringLiteral("/delete/view/"));
            if (url.contains(QStringLiteral("/delete/view/"))) {
                result.reasonCode = QStringLiteral("delete_view_forbidden");
            } else if (result.errorInfo.contains(QStringLiteral("삭제"))) {
                result.reasonCode = QStringLiteral("deleted_or_forbidden");
            } else {
                result.reasonCode = QStringLiteral("forbidden_error_page");
            }
            return result;
        }

        if (result.errorTitle.contains(QStringLiteral("서비스 에러가 발생했습니다"))) {
            result.responseClass = ResponseClass::ServiceErrorPage;
            result.reasonCode = QStringLiteral("service_error_page");
            return result;
        }
    }

    if (body.contains(QStringLiteral("data-role=\"comment-row\"")) || body.contains(QStringLiteral("comment-row"))) {
        result.responseClass = ResponseClass::CommentFragment;
        result.reasonCode = QStringLiteral("comment_rows_present");
        return result;
    }

    if (articleMarkers) {
        result.responseClass = ResponseClass::NormalHtml;
        result.reasonCode = QStringLiteral("normal_article_html");
        return result;
    }

    if (body.contains(QStringLiteral("altcha"))
        || body.contains(QStringLiteral("captcha"))
        || body.contains(QStringLiteral("캡차"))
        || body.contains(QStringLiteral("자동등록방지"))
        || body.contains(QStringLiteral("로봇이 아닙니다"))
        || lowered.contains(QStringLiteral("i'm not a robot"))) {
        result.responseClass = ResponseClass::CaptchaRequiredPage;
        result.reasonCode = QStringLiteral("captcha_required");
        return result;
    }

    if ((body.contains(QStringLiteral("2단계 인증"))
         || body.contains(QStringLiteral("이차 인증"))
         || body.contains(QStringLiteral("일회용 인증번호"))
         || body.contains(QStringLiteral("otp"))
         || lowered.contains(QStringLiteral("two-factor"))
         || lowered.contains(QStringLiteral("one-time password")))
        && (body.contains(QStringLiteral("인증번호"))
            || body.contains(QStringLiteral("otp"))
            || body.contains(QStringLiteral("2단계"))
            || body.contains(QStringLiteral("two-factor")))) {
        result.responseClass = ResponseClass::OtpRequiredPage;
        result.reasonCode = QStringLiteral("otp_required");
        return result;
    }

    if ((body.contains(QStringLiteral("이메일 인증")) || body.contains(QStringLiteral("메일 인증"))
         || body.contains(QStringLiteral("email verification")) || lowered.contains(QStringLiteral("verify your email")))
        && (body.contains(QStringLiteral("modal")) || body.contains(QStringLiteral("인증 후 이용"))
            || body.contains(QStringLiteral("인증이 필요")) || body.contains(QStringLiteral("verification required")))) {
        result.responseClass = ResponseClass::EmailVerificationRequiredPage;
        result.reasonCode = QStringLiteral("email_verification_required");
        return result;
    }

    if (body.contains(QStringLiteral("id=\"loginForm\"")) || body.contains(QStringLiteral("/service/auth/login"))) {
        result.responseClass = ResponseClass::LoginPage;
        result.reasonCode = QStringLiteral("login_required");
        return result;
    }

    result.responseClass = ResponseClass::NormalHtml;
    result.reasonCode = QStringLiteral("normal_html");
    return result;
}

QString ResponseClassifier::extractFirst(const QString &html, const QString &pattern)
{
    const QRegularExpression rx(pattern, QRegularExpression::DotMatchesEverythingOption);
    const QRegularExpressionMatch match = rx.match(html);
    if (!match.hasMatch()) {
        return QString();
    }
    return match.captured(1).remove(QRegularExpression(QStringLiteral("<[^>]+>"))).simplified();
}

bool ResponseClassifier::hasArticleMarkers(const QString &html)
{
    int markerCount = 0;
    const QStringList strongMarkers = {
        QStringLiteral("class=\"post_article\""),
        QStringLiteral("class='post_article'"),
        QStringLiteral("class=\"post_view\""),
        QStringLiteral("class='post_view'"),
        QStringLiteral("class=\"post_content\""),
        QStringLiteral("class='post_content'"),
        QStringLiteral("class=\"post_author\""),
        QStringLiteral("class='post_author'"),
        QStringLiteral("id=\"subject\""),
        QStringLiteral("id='subject'"),
        QStringLiteral("id=\"content\""),
        QStringLiteral("id='content'"),
        QStringLiteral("class=\"board_name\""),
        QStringLiteral("class='board_name'")
    };

    for (const QString &marker : strongMarkers) {
        if (html.contains(marker)) {
            ++markerCount;
        }
    }

    return markerCount >= 2;
}
