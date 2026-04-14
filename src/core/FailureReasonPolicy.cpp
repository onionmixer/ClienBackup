#include "core/FailureReasonPolicy.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

namespace {

QString normalizeSingleToken(const QString &token)
{
    QString normalized = token.trimmed().toLower();
    if (normalized.startsWith(QStringLiteral("failed_comment_thread_job:"))) {
        normalized = normalized.mid(QStringLiteral("failed_comment_thread_job:").size()).trimmed();
    }
    return normalized;
}

} // namespace

namespace FailureReasonPolicy {

QString normalizeReasonCode(const QString &reasonCode)
{
    const QStringList tokens = reasonCode.split(QLatin1Char(';'), Qt::SkipEmptyParts);
    for (const QString &token : tokens) {
        const QString normalized = normalizeSingleToken(token);
        if (!normalized.isEmpty()) {
            return normalized;
        }
    }

    return normalizeSingleToken(reasonCode);
}

QString extractReasonCodeFromPayload(const QString &payloadJson)
{
    if (payloadJson.trimmed().isEmpty()) {
        return QString();
    }

    const QJsonDocument document = QJsonDocument::fromJson(payloadJson.toUtf8());
    if (!document.isObject()) {
        return QString();
    }

    const QJsonObject object = document.object();
    const QStringList keys = {
        QStringLiteral("last_failure_reason"),
        QStringLiteral("failure_reason"),
        QStringLiteral("verification_repair_reason")
    };

    for (const QString &key : keys) {
        const QString normalized = normalizeReasonCode(object.value(key).toString());
        if (!normalized.isEmpty()) {
            return normalized;
        }
    }

    return QString();
}

bool isCommentRepairableReason(const QString &reasonCode, bool includeExtendedReasons)
{
    static const QSet<QString> baseReasons = {
        QStringLiteral("missing_comment_json"),
        QStringLiteral("unreadable_comment_json"),
        QStringLiteral("invalid_comment_json"),
        QStringLiteral("comment_sn_mismatch"),
        QStringLiteral("missing_comment_html"),
        QStringLiteral("missing_comment_image_asset"),
        QStringLiteral("missing_comment_media_asset"),
        QStringLiteral("missing_comment_alternate_asset"),
        QStringLiteral("missing_comment_poster_asset"),
        QStringLiteral("missing_comment_thread_job"),
        QStringLiteral("missing_comment_thread_revision")
    };

    const QString normalized = normalizeReasonCode(reasonCode);
    if (baseReasons.contains(normalized)) {
        return true;
    }
    if (!includeExtendedReasons) {
        return false;
    }

    return normalized == QStringLiteral("comment_thread_fetch_failed")
        || normalized == QStringLiteral("comment_save_failed");
}

bool isCommentExcludedFromManualRetry(const QString &reasonCode)
{
    const QString normalized = normalizeReasonCode(reasonCode);
    return normalized == QStringLiteral("empty_comment_fragment_abnormal")
        || normalized == QStringLiteral("empty_comment_fragment_abnormal_expected_positive")
        || normalized == QStringLiteral("comment_parser_mismatch");
}

bool isCommentManualRetryAllowed(const QString &reasonCode, bool includeUnknownReason)
{
    const QString normalized = normalizeReasonCode(reasonCode);
    if (normalized.isEmpty()) {
        return includeUnknownReason;
    }

    if (isCommentRepairableReason(normalized, true)) {
        return true;
    }

    return isCommentExcludedFromManualRetry(normalized);
}

} // namespace FailureReasonPolicy

